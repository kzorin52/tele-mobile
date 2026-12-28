/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_media_picker.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "core/application.h"
#include "platform/ios/pasteboard_ios.h"
#include "platform/platform_specific.h"

#include <AVFoundation/AVFoundation.h>
#include <ImageIO/ImageIO.h>
#include <Photos/Photos.h>
#include <PhotosUI/PhotosUI.h>
#include <QuickLook/QuickLook.h>
#include <UIKit/UIKit.h>
#include <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <objc/runtime.h>

namespace Platform::MediaPicker {
namespace {

using ItemDone = void(^)(NSURL *result);

constexpr auto kProgressDelay = crl::time(400);
constexpr auto kLoadUnits = 50;
constexpr auto kConvertUnits = 50;
constexpr auto kConvertTotal = int64_t(1000);
constexpr auto kConvertUpdateInterval = crl::time(200);
constexpr auto kVideoDurationLimit = NSTimeInterval(3600);
constexpr auto kJpegQuality = 0.92;
constexpr auto kInboxFresh = NSTimeInterval(60);

NSString * const kTemporaryFolder = @"tele-files";
char OwnerKey = 0;

[[nodiscard]] NSString *TemporaryRoot() {
	return [NSTemporaryDirectory()
		stringByAppendingPathComponent:kTemporaryFolder];
}

void ClearTemporary() {
	static auto Cleared = false;
	if (std::exchange(Cleared, true)) {
		return;
	}
	@autoreleasepool {

	NSFileManager *manager = [NSFileManager defaultManager];
	NSString *root = TemporaryRoot();
	[manager
		moveItemAtPath:root
		toPath:[root stringByAppendingPathExtension:
			[NSUUID UUID].UUIDString]
		error:nil];
	NSDate *fresh = [NSDate dateWithTimeIntervalSinceNow:-kInboxFresh];
	NSMutableArray<NSString*> *old = [NSMutableArray array];
	for (NSString *name in [manager
			contentsOfDirectoryAtPath:NSTemporaryDirectory()
			error:nil]) {
		NSString *path = [NSTemporaryDirectory()
			stringByAppendingPathComponent:name];
		const auto inbox = [name hasSuffix:@"-Inbox"]
			&& ([[manager attributesOfItemAtPath:path error:nil]
				.fileModificationDate compare:fresh] == NSOrderedAscending);
		if (inbox || [name hasPrefix:kTemporaryFolder]) {
			[old addObject:path];
		}
	}
	dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
		for (NSString *path in old) {
			[[NSFileManager defaultManager] removeItemAtPath:path error:nil];
		}
	});

	}
}

[[nodiscard]] NSURL *CreateFolder() {
	NSString *path = [TemporaryRoot()
		stringByAppendingPathComponent:[NSUUID UUID].UUIDString];
	NSError *error = nil;
	if (![[NSFileManager defaultManager]
			createDirectoryAtPath:path
			withIntermediateDirectories:YES
			attributes:nil
			error:&error]) {
		LOG(("Media Picker Error: folder, %1").arg(
			NS2QString([error description])));
	}
	return [NSURL fileURLWithPath:path isDirectory:YES];
}

[[nodiscard]] UIWindow *ActiveWindow() {
	UIWindow *result = nil;
	for (UIScene *scene in [UIApplication sharedApplication].connectedScenes) {
		if (![scene isKindOfClass:[UIWindowScene class]]) {
			continue;
		}
		UIWindow *window = ((UIWindowScene*)scene).keyWindow;
		if (!window) {
			continue;
		} else if (scene.activationState
			== UISceneActivationStateForegroundActive) {
			return window;
		}
		result = window;
	}
	return result;
}

[[nodiscard]] UIViewController *TopViewController() {
	UIViewController *result = ActiveWindow().rootViewController;
	while (result.presentedViewController
		&& !result.presentedViewController.isBeingDismissed) {
		result = result.presentedViewController;
	}
	return result;
}

void Present(UIViewController *controller) {
	if (Core::App().passcodeLocked()) {
		return;
	}
	UIViewController *parent = TopViewController();
	UIView *view = parent.view;
	if (UIPopoverPresentationController *popover
			= controller.popoverPresentationController) {
		const auto bounds = view.bounds;
		popover.sourceView = view;
		popover.sourceRect = CGRectMake(
			CGRectGetMidX(bounds),
			CGRectGetMaxY(bounds) - view.safeAreaInsets.bottom - 1,
			1,
			1);
		popover.permittedArrowDirections = UIPopoverArrowDirection(0);
	}
	[parent presentViewController:controller animated:YES completion:nil];
}

void SetOwner(UIViewController *controller, id owner) {
	objc_setAssociatedObject(
		controller,
		&OwnerKey,
		owner,
		OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

[[nodiscard]] NSString *SafeName(NSString *name) {
	return [name stringByReplacingOccurrencesOfString:@"/" withString:@"_"];
}

[[nodiscard]] NSURL *Import(NSURL *source, NSString *name) {
	NSURL *target = [CreateFolder() URLByAppendingPathComponent:name];
	NSFileManager *manager = [NSFileManager defaultManager];
	NSError *error = nil;
	if ([manager moveItemAtURL:source toURL:target error:nil]
		|| [manager copyItemAtURL:source toURL:target error:&error]) {
		return target;
	}
	LOG(("Media Picker Error: import, %1").arg(
		NS2QString([error description])));
	return nil;
}

[[nodiscard]] NSURL *ImportDocument(NSURL *source) {
	const auto access = [source startAccessingSecurityScopedResource];
	const auto guard = gsl::finally([&] {
		if (access) {
			[source stopAccessingSecurityScopedResource];
		}
	});
	NSNumber *directory = nil;
	[source
		getResourceValue:&directory
		forKey:NSURLIsDirectoryKey
		error:nil];
	if (!directory.boolValue) {
		return Import(source, source.lastPathComponent);
	}
	__block NSURL *result = nil;
	NSFileCoordinator *coordinator = [[[NSFileCoordinator alloc]
		initWithFilePresenter:nil] autorelease];
	[coordinator
		coordinateReadingItemAtURL:source
		options:NSFileCoordinatorReadingForUploading
		error:nil
		byAccessor:^(NSURL *archive) {
			result = [Import(archive, [source.lastPathComponent
				stringByAppendingPathExtension:@"zip"]) retain];
		}];
	return [result autorelease];
}

[[nodiscard]] NSURL *ConvertToJpeg(NSURL *source) {
	NSURL *target = [[source URLByDeletingPathExtension]
		URLByAppendingPathExtension:@"jpg"];
	const auto image = CGImageSourceCreateWithURL(
		(CFURLRef)source,
		nullptr);
	if (!image) {
		return nil;
	}
	const auto imageGuard = gsl::finally([&] { CFRelease(image); });
	const auto destination = CGImageDestinationCreateWithURL(
		(CFURLRef)target,
		(CFStringRef)UTTypeJPEG.identifier,
		1,
		nullptr);
	if (!destination) {
		return nil;
	}
	const auto guard = gsl::finally([&] { CFRelease(destination); });
	CGImageDestinationAddImageFromSource(
		destination,
		image,
		0,
		(CFDictionaryRef)@{
			(id)kCGImageDestinationLossyCompressionQuality: @(kJpegQuality),
		});
	return CGImageDestinationFinalize(destination) ? target : nil;
}

[[nodiscard]] bool KeepsImageFormat(NSURL *file) {
	UTType *type = [UTType typeWithFilenameExtension:file.pathExtension];
	return [type conformsToType:UTTypeJPEG]
		|| [type conformsToType:UTTypePNG]
		|| [type conformsToType:UTTypeGIF]
		|| [type conformsToType:UTTypeWebP];
}

void PrepareImage(NSURL *file, ItemDone done) {
	NSURL *converted = KeepsImageFormat(file) ? nil : ConvertToJpeg(file);
	done(converted ? converted : file);
}

[[nodiscard]] bool IsH264(AVAsset *asset) {
	AVAssetTrack *track = [asset
		tracksWithMediaType:AVMediaTypeVideo].firstObject;
	const auto format = (CMFormatDescriptionRef)
		track.formatDescriptions.firstObject;
	return format
		&& (CMFormatDescriptionGetMediaSubType(format)
			== kCMVideoCodecType_H264);
}

void ExportVideo(
		NSURL *file,
		NSArray<NSString*> *presets,
		NSProgress *progress,
		ItemDone done) {
	if (!presets.count || progress.cancelled) {
		done(file);
		return;
	}
	const auto next = ^{
		ExportVideo(
			file,
			[presets subarrayWithRange:NSMakeRange(1, presets.count - 1)],
			progress,
			done);
	};
	NSURL *target = [CreateFolder() URLByAppendingPathComponent:
		[file.lastPathComponent.stringByDeletingPathExtension
			stringByAppendingPathExtension:@"mp4"]];
	AVURLAsset *asset = [AVURLAsset assetWithURL:file];
	AVAssetExportSession *session = [[[AVAssetExportSession alloc]
		initWithAsset:asset
		presetName:presets.firstObject] autorelease];
	if (![session.supportedFileTypes containsObject:AVFileTypeMPEG4]) {
		next();
		return;
	}
	session.outputURL = target;
	session.outputFileType = AVFileTypeMPEG4;
	session.shouldOptimizeForNetworkUse = YES;
	session.metadataItemFilter
		= [AVMetadataItemFilter metadataItemFilterForSharing];
	progress.cancellationHandler = ^{
		[session cancelExport];
	};
	const auto timer = dispatch_source_create(
		DISPATCH_SOURCE_TYPE_TIMER,
		0,
		0,
		dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
	dispatch_source_set_timer(
		timer,
		DISPATCH_TIME_NOW,
		kConvertUpdateInterval * NSEC_PER_MSEC,
		0);
	dispatch_source_set_event_handler(timer, ^{
		progress.completedUnitCount = int64_t(
			session.progress * progress.totalUnitCount);
	});
	dispatch_resume(timer);
	[session exportAsynchronouslyWithCompletionHandler:^{
		dispatch_source_cancel(timer);
		dispatch_release(timer);
		progress.cancellationHandler = nil;
		if (session.status == AVAssetExportSessionStatusCompleted) {
			[[NSFileManager defaultManager] removeItemAtURL:file error:nil];
			done(target);
			return;
		}
		LOG(("Media Picker Error: mp4, %1").arg(
			NS2QString([session.error description])));
		[[NSFileManager defaultManager] removeItemAtURL:target error:nil];
		next();
	}];
}

void PrepareVideo(NSURL *file, NSProgress *progress, ItemDone done) {
	const auto h264 = IsH264([AVURLAsset assetWithURL:file]);
	if (h264 && [file.pathExtension
			caseInsensitiveCompare:@"mp4"] == NSOrderedSame) {
		done(file);
		return;
	}
	ExportVideo(
		file,
		(h264
			? @[ AVAssetExportPresetPassthrough ]
			: @[
				AVAssetExportPresetHighestQuality,
				AVAssetExportPresetPassthrough ]),
		progress,
		done);
}

[[nodiscard]] NSString *ImageTypeIdentifier(NSItemProvider *provider) {
	NSArray<NSString*> *list = provider.registeredTypeIdentifiers;
	for (UTType *type in @[
			UTTypeGIF,
			UTTypeJPEG,
			UTTypePNG,
			UTTypeWebP ]) {
		if ([list containsObject:type.identifier]) {
			return type.identifier;
		}
	}
	for (NSString *identifier in list) {
		if ([[UTType typeWithIdentifier:identifier]
				conformsToType:UTTypeImage]) {
			return identifier;
		}
	}
	return nil;
}

[[nodiscard]] NSString *CameraName(NSString *extension) {
	NSDateFormatter *formatter = [[[NSDateFormatter alloc] init] autorelease];
	formatter.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
	formatter.dateFormat = @"yyyyMMdd_HHmmss";
	return [NSString
		stringWithFormat:@"IMG_%@.%@",
		[formatter stringFromDate:[NSDate date]],
		extension];
}

} // namespace
} // namespace Platform::MediaPicker

using namespace Platform;
using namespace Platform::MediaPicker;

@interface TeleMediaPicker : NSObject<
	PHPickerViewControllerDelegate,
	UIDocumentPickerDelegate,
	UIImagePickerControllerDelegate,
	UINavigationControllerDelegate>

- (instancetype)initWithRequest:(const Request&)request
	done:(Fn<void(QStringList&&)>)done
	failed:(Fn<void()>)failed;
- (void)showLibrary;
- (void)showDocuments;
- (void)requestCamera;

@end

@implementation TeleMediaPicker {
	Request _request;
	Fn<void(QStringList&&)> _done;
	Fn<void()> _failed;
	NSProgress *_progress;
	Fn<void()> _hideProgress;
	BOOL _loaded;
	BOOL _finished;
}

- (instancetype)initWithRequest:(const Request&)request
		done:(Fn<void(QStringList&&)>)done
		failed:(Fn<void()>)failed {
	if (self = [super init]) {
		_request = request;
		_done = done;
		_failed = failed;
	}
	return self;
}

- (void)dealloc {
	[self finish:QStringList()];
	[_progress release];
	[super dealloc];
}

- (void)finish:(QStringList)paths {
	if (_finished) {
		return;
	}
	_finished = YES;
	crl::on_main([
		=,
		done = base::take(_done),
		failed = base::take(_failed)
	]() mutable {
		if (paths.isEmpty()) {
			failed();
		} else {
			done(std::move(paths));
		}
	});
}

- (void)showLibrary {
	PHPickerConfiguration *configuration = [[[PHPickerConfiguration alloc]
		init] autorelease];
	configuration.selectionLimit = _request.multiple ? 0 : 1;
	configuration.selection = PHPickerConfigurationSelectionOrdered;
	configuration.preferredAssetRepresentationMode
		= PHPickerConfigurationAssetRepresentationModeCurrent;
	configuration.filter = (_request.photos && _request.videos)
		? [PHPickerFilter anyFilterMatchingSubfilters:@[
			PHPickerFilter.imagesFilter,
			PHPickerFilter.videosFilter ]]
		: _request.photos
		? PHPickerFilter.imagesFilter
		: PHPickerFilter.videosFilter;
	PHPickerViewController *controller = [[[PHPickerViewController alloc]
		initWithConfiguration:configuration] autorelease];
	controller.delegate = self;
	SetOwner(controller, self);
	Present(controller);
}

- (void)showDocuments {
	NSMutableArray<UTType*> *types = [NSMutableArray array];
	for (const auto &extension : _request.extensions) {
		UTType *type = [UTType
			typeWithFilenameExtension:Q2NSString(extension)];
		if (!type || type.dynamic) {
			[types removeAllObjects];
			break;
		}
		[types addObject:type];
	}
	if (!types.count) {
		[types addObject:UTTypeItem];
	}
	UIDocumentPickerViewController *controller
		= [[[UIDocumentPickerViewController alloc]
			initForOpeningContentTypes:types
			asCopy:YES] autorelease];
	controller.allowsMultipleSelection = _request.multiple;
	controller.shouldShowFileExtensions = YES;
	controller.delegate = self;
	SetOwner(controller, self);
	Present(controller);
}

- (void)requestCamera {
	const auto type = PermissionType::Camera;
	const auto status = GetPermissionStatus(type);
	if (status == PermissionStatus::Granted) {
		[self showCamera];
		return;
	} else if (status == PermissionStatus::Denied) {
		Tele::Mobile::ShowCameraDenied();
		[self finish:QStringList()];
		return;
	}
	[self retain];
	RequestPermission(type, [=](PermissionStatus status) {
		if (status == PermissionStatus::Granted) {
			[self showCamera];
		} else {
			[self finish:QStringList()];
		}
		[self release];
	});
}

- (void)showCamera {
	NSMutableArray<NSString*> *types = [NSMutableArray array];
	if (_request.photos) {
		[types addObject:UTTypeImage.identifier];
	}
	if (_request.videos) {
		[types addObject:UTTypeMovie.identifier];
	}
	UIImagePickerController *controller = [[[UIImagePickerController alloc]
		init] autorelease];
	controller.sourceType = UIImagePickerControllerSourceTypeCamera;
	controller.mediaTypes = types;
	controller.videoQuality = UIImagePickerControllerQualityTypeHigh;
	controller.videoMaximumDuration = kVideoDurationLimit;
	controller.delegate = self;
	SetOwner(controller, self);
	Present(controller);
}

- (void)startProgress:(NSInteger)count {
	_progress = [[NSProgress
		progressWithTotalUnitCount:count * (kLoadUnits + kConvertUnits)]
		retain];
	dispatch_after(
		dispatch_time(DISPATCH_TIME_NOW, kProgressDelay * NSEC_PER_MSEC),
		dispatch_get_main_queue(),
		^{
			[self retain];
			crl::on_main([=] {
				if (!_loaded) {
					[self showProgress];
				}
				[self release];
			});
		});
}

- (void)showProgress {
	const auto progress = std::shared_ptr<NSProgress>(
		[_progress retain],
		[](NSProgress *value) { [value release]; });
	_hideProgress = Tele::Mobile::ShowPreparingBox([=] {
		return float64(progress.get().fractionCompleted);
	}, [=] {
		if (!progress.get().finished) {
			[progress.get() cancel];
		}
	});
}

- (void)load:(NSInteger)count
		item:(NSProgress*(^)(
			NSInteger index,
			NSProgress *convert,
			ItemDone done))item {
	[self startProgress:count];
	NSProgress *progress = _progress;
	NSMutableDictionary<NSNumber*, id> *results
		= [NSMutableDictionary dictionary];
	const auto group = dispatch_group_create();
	for (auto i = NSInteger(0); i != count; ++i) {
		dispatch_group_enter(group);
		NSProgress *convert = [NSProgress
			discreteProgressWithTotalUnitCount:kConvertTotal];
		[progress addChild:convert withPendingUnitCount:kConvertUnits];
		NSProgress *child = item(i, convert, ^(NSURL *result) {
			@synchronized (results) {
				if (results[@(i)]) {
					return;
				}
				results[@(i)] = result ? result : (id)[NSNull null];
			}
			convert.completedUnitCount = kConvertTotal;
			dispatch_group_leave(group);
		});
		if (child) {
			[progress addChild:child withPendingUnitCount:kLoadUnits];
		}
	}
	dispatch_group_notify(group, dispatch_get_main_queue(), ^{
		_loaded = YES;
		auto paths = QStringList();
		if (!progress.cancelled) {
			for (auto i = NSInteger(0); i != count; ++i) {
				id result = results[@(i)];
				if ([result isKindOfClass:[NSURL class]]) {
					paths.push_back(NS2QString([result path]));
				}
			}
		}
		const auto failed = !progress.cancelled
			&& (NSInteger(paths.size()) < count);
		[self retain];
		crl::on_main([=] {
			if (const auto hide = base::take(_hideProgress)) {
				hide();
			}
			if (failed) {
				Tele::Mobile::ShowMediaFailed();
			}
			[self finish:paths];
			[self release];
		});
	});
	dispatch_release(group);
}

- (void)picker:(PHPickerViewController*)picker
		didFinishPicking:(NSArray<PHPickerResult*>*)results {
	picker.delegate = nil;
	[picker dismissViewControllerAnimated:YES completion:nil];
	if (!results.count) {
		[self finish:QStringList()];
		return;
	}
	[self
		load:NSInteger(results.count)
		item:^(NSInteger index, NSProgress *convert, ItemDone done) {
			NSItemProvider *provider = results[index].itemProvider;
			NSString *image = ImageTypeIdentifier(provider);
			NSString *name = provider.suggestedName;
			return [provider
				loadFileRepresentationForTypeIdentifier:(image
					? image
					: UTTypeMovie.identifier)
				completionHandler:^(NSURL *url, NSError *error) {
					if (!url) {
						LOG(("Media Picker Error: load, %1").arg(
							NS2QString([error description])));
						done(nil);
						return;
					}
					NSString *file = name.length
						? [SafeName(name)
							stringByAppendingPathExtension:url.pathExtension]
						: url.lastPathComponent;
					NSURL *imported = Import(url, file);
					if (!imported) {
						done(nil);
					} else if (image) {
						PrepareImage(imported, done);
					} else {
						PrepareVideo(imported, convert, done);
					}
				}];
		}];
}

- (void)documentPicker:(UIDocumentPickerViewController*)controller
		didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
	if (!urls.count) {
		[self finish:QStringList()];
		return;
	}
	[self
		load:NSInteger(urls.count)
		item:^NSProgress*(
			NSInteger index,
			NSProgress *convert,
			ItemDone done) {
			NSURL *url = urls[index];
			dispatch_async(
				dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0),
				^{
					@autoreleasepool {
						done(ImportDocument(url));
					}
				});
			return nil;
		}];
}

- (void)documentPickerWasCancelled:
		(UIDocumentPickerViewController*)controller {
	[self finish:QStringList()];
}

- (void)imagePickerController:(UIImagePickerController*)picker
		didFinishPickingMediaWithInfo:
			(NSDictionary<UIImagePickerControllerInfoKey, id>*)info {
	NSURL *video = info[UIImagePickerControllerMediaURL];
	UIImage *photo = info[UIImagePickerControllerOriginalImage];
	[picker dismissViewControllerAnimated:YES completion:nil];
	[self load:1 item:^NSProgress*(
			NSInteger index,
			NSProgress *convert,
			ItemDone done) {
		dispatch_async(
			dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0),
			^{
				@autoreleasepool {
					if (video) {
						NSURL *file = Import(
							video,
							CameraName(video.pathExtension));
						if (file) {
							PrepareVideo(file, convert, done);
						} else {
							done(nil);
						}
						return;
					}
					NSURL *file = [CreateFolder()
						URLByAppendingPathComponent:CameraName(@"jpg")];
					NSData *bytes = UIImageJPEGRepresentation(
						photo,
						kJpegQuality);
					done([bytes writeToURL:file atomically:NO] ? file : nil);
				}
			});
		return nil;
	}];
}

- (void)imagePickerControllerDidCancel:(UIImagePickerController*)picker {
	[picker dismissViewControllerAnimated:YES completion:nil];
	[self finish:QStringList()];
}

@end

@interface TelePreviewSource : NSObject<QLPreviewControllerDataSource>

- (instancetype)initWithURL:(NSURL*)url;

@end

@implementation TelePreviewSource {
	NSURL *_url;
}

- (instancetype)initWithURL:(NSURL*)url {
	if (self = [super init]) {
		_url = [url retain];
	}
	return self;
}

- (void)dealloc {
	[_url release];
	[super dealloc];
}

- (NSInteger)numberOfPreviewItemsInPreviewController:
		(QLPreviewController*)controller {
	return 1;
}

- (id<QLPreviewItem>)previewController:(QLPreviewController*)controller
		previewItemAtIndex:(NSInteger)index {
	return _url;
}

@end

namespace Platform::MediaPicker {

bool CameraAvailable() {
	static const auto result = bool([UIImagePickerController
		isSourceTypeAvailable:UIImagePickerControllerSourceTypeCamera]);
	return result;
}

void Show(
		const Request &request,
		Source source,
		Fn<void(QStringList &&paths)> done,
		Fn<void()> failed) {
	@autoreleasepool {

	TeleMediaPicker *picker = [[[TeleMediaPicker alloc]
		initWithRequest:request
		done:std::move(done)
		failed:std::move(failed)] autorelease];
	switch (source) {
	case Source::Library: [picker showLibrary]; break;
	case Source::Camera: [picker requestCamera]; break;
	default: [picker showDocuments]; break;
	}

	}
}

void Share(const QString &path) {
	@autoreleasepool {

	NSString *file = Q2NSString(path);
	auto directory = BOOL(NO);
	if (![[NSFileManager defaultManager]
			fileExistsAtPath:file
			isDirectory:&directory]) {
		return;
	}
	NSURL *url = [NSURL fileURLWithPath:file isDirectory:directory];
	Present([[[UIActivityViewController alloc]
		initWithActivityItems:@[ url ]
		applicationActivities:nil] autorelease]);

	}
}

void Share(const QStringList &paths) {
	@autoreleasepool {

	NSMutableArray *urls = [NSMutableArray arrayWithCapacity:paths.size()];
	for (const auto &path : paths) {
		[urls addObject:[NSURL fileURLWithPath:Q2NSString(path)]];
	}
	Present([[[UIActivityViewController alloc]
		initWithActivityItems:urls
		applicationActivities:nil] autorelease]);

	}
}

void Preview(const QString &path) {
	@autoreleasepool {

	NSURL *url = [NSURL fileURLWithPath:Q2NSString(path)];
	if (![QLPreviewController canPreviewItem:url]) {
		Share(path);
		return;
	}
	TelePreviewSource *source = [[[TelePreviewSource alloc]
		initWithURL:url] autorelease];
	QLPreviewController *controller = [[[QLPreviewController alloc]
		init] autorelease];
	controller.dataSource = source;
	SetOwner(controller, source);
	Present(controller);

	}
}

void SaveToPhotos(const QString &path, bool video, Fn<void(bool)> done) {
	@autoreleasepool {

	NSURL *url = [NSURL fileURLWithPath:Q2NSString(path)];
	[PHPhotoLibrary
		requestAuthorizationForAccessLevel:PHAccessLevelAddOnly
		handler:^(PHAuthorizationStatus status) {
			if (status != PHAuthorizationStatusAuthorized
				&& status != PHAuthorizationStatusLimited) {
				crl::on_main([=] { done(false); });
				return;
			}
			[[PHPhotoLibrary sharedPhotoLibrary]
				performChanges:^{
					PHAssetCreationRequest *request
						= [PHAssetCreationRequest creationRequestForAsset];
					[request
						addResourceWithType:(video
							? PHAssetResourceTypeVideo
							: PHAssetResourceTypePhoto)
						fileURL:url
						options:nil];
				}
				completionHandler:^(BOOL success, NSError *error) {
					if (!success) {
						LOG(("Media Picker Error: photos, %1").arg(
							NS2QString([error description])));
					}
					crl::on_main([=] { done(success); });
				}];
		}];

	}
}

QString CreateTemporaryFolder() {
	ClearTemporary();
	@autoreleasepool {

	return NS2QString(CreateFolder().path) + '/';

	}
}

void Start() {
	RegisterPasteboardImages();
	ClearTemporary();
}

} // namespace Platform::MediaPicker
