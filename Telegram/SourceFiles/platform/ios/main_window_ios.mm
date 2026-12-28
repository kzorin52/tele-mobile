/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_main_window.h"

#include <UIKit/UIKit.h>

@interface TeleStatusBarTap : UIScrollView<UIScrollViewDelegate>
- (instancetype)initWithWidth:(CGFloat)width callback:(Fn<void()>)callback;
@end

@implementation TeleStatusBarTap {
	Fn<void()> _callback;
}

- (instancetype)initWithWidth:(CGFloat)width callback:(Fn<void()>)callback {
	if (self = [super initWithFrame:CGRectMake(0, 0, width, 1)]) {
		_callback = std::move(callback);
		self.autoresizingMask = UIViewAutoresizingFlexibleWidth;
		self.contentInsetAdjustmentBehavior
			= UIScrollViewContentInsetAdjustmentNever;
		self.backgroundColor = UIColor.clearColor;
		self.showsVerticalScrollIndicator = NO;
		self.showsHorizontalScrollIndicator = NO;
		self.accessibilityElementsHidden = YES;
		self.scrollsToTop = YES;
		self.contentSize = CGSizeMake(1, 3);
		self.contentOffset = CGPointMake(0, 1);
		self.delegate = self;
	}
	return self;
}

- (BOOL)scrollViewShouldScrollToTop:(UIScrollView*)scrollView {
	crl::on_main(_callback);
	return NO;
}

@end

namespace Platform {

void SetSystemBarsDark(not_null<QWidget*> window, bool dark) {
	const auto view = reinterpret_cast<UIView*>(window->internalWinId());
	UIViewController *root = view.window.rootViewController;
	const auto style = dark
		? UIUserInterfaceStyleDark
		: UIUserInterfaceStyleLight;
	if (root && root.overrideUserInterfaceStyle != style) {
		root.overrideUserInterfaceStyle = style;
		[root setNeedsStatusBarAppearanceUpdate];
	}
}

void SetupStatusBarTap(not_null<QWidget*> window, Fn<void()> callback) {
	const auto view = reinterpret_cast<UIView*>(window->internalWinId());
	TeleStatusBarTap *tap = [[[TeleStatusBarTap alloc]
		initWithWidth:view.bounds.size.width
		callback:std::move(callback)] autorelease];
	[view addSubview:tap];
}

} // namespace Platform
