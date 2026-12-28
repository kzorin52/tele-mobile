#include "platform.h"

#include <QtCore/QStringList>

#import <UIKit/UIKit.h>

#include <pthread.h>

using namespace Qt::StringLiterals;

namespace {

UIWindow *KeyWindow() {
	for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
		if ([scene isKindOfClass:UIWindowScene.class]) {
			for (UIWindow *window in static_cast<UIWindowScene*>(scene).windows) {
				if (window.rootViewController) {
					return window;
				}
			}
		}
	}
	return nil;
}

void Describe(UIView *view, int depth, QString &result) {
	const auto frame = view.frame;
	result += QString("%1%2 frame=%3,%4 %5x%6 opaque=%7 hidden=%8 layer=%9\n")
		.arg(QString(depth * 2, ' '))
		.arg(QString::fromNSString(NSStringFromClass(view.class)))
		.arg(frame.origin.x)
		.arg(frame.origin.y)
		.arg(frame.size.width)
		.arg(frame.size.height)
		.arg(view.layer.opaque)
		.arg(view.hidden)
		.arg(QString::fromNSString(NSStringFromClass(view.layer.class)));
	for (UIView *child in view.subviews) {
		Describe(child, depth + 1, result);
	}
}

}

size_t MainStackSize() {
	return pthread_get_stacksize_np(pthread_self());
}

QString NativeState() {
	const auto window = KeyWindow();
	if (!window) {
		return u"no window"_s;
	}
	const auto insets = window.safeAreaInsets;
	const auto root = window.rootViewController.view;
	auto result = QString("ios=%1 scale=%2 insets=%3,%4,%5,%6 rootBounds=%7,%8 rootLayerTransform=%9\n")
		.arg(QString::fromNSString(UIDevice.currentDevice.systemVersion))
		.arg(window.screen.scale)
		.arg(insets.left)
		.arg(insets.top)
		.arg(insets.right)
		.arg(insets.bottom)
		.arg(root.bounds.origin.x)
		.arg(root.bounds.origin.y)
		.arg(root.layer.sublayerTransform.m42);
	Describe(window, 0, result);
	return result;
}

QString PasteboardState() {
	auto result = QStringList();
	const auto pasteboard = UIPasteboard.generalPasteboard;
	for (NSString *type in pasteboard.pasteboardTypes) {
		result.push_back(QString("%1=%2")
			.arg(QString::fromNSString(type))
			.arg([pasteboard dataForPasteboardType:type].length));
	}
	return result.join(' ');
}

bool SaveScreen(const QString &path) {
	const auto window = KeyWindow();
	if (!window) {
		return false;
	}
	const auto renderer = [[UIGraphicsImageRenderer alloc] initWithBounds:window.bounds];
	const auto image = [renderer imageWithActions:^(UIGraphicsImageRendererContext *) {
		[window drawViewHierarchyInRect:window.bounds afterScreenUpdates:NO];
	}];
	[renderer release];
	return [UIImagePNGRepresentation(image) writeToFile:path.toNSString() atomically:YES];
}
