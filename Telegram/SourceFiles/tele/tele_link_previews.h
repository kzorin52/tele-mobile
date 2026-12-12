#pragma once

#include "data/data_drafts.h"

class WebPageData;
struct FullMsgId;
struct MessageLinkRange;

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Ui {
class InputField;
class Show;
class VerticalLayout;
} // namespace Ui

namespace HistoryView::Controls {
class WebpageProcessor;
class WebpageResolver;
} // namespace HistoryView::Controls

namespace Tele {

void NotifyFieldPaste(not_null<Ui::InputField*> field, QString text);
void SetupLinkPreviews(
	not_null<Ui::InputField*> field,
	not_null<HistoryView::Controls::WebpageProcessor*> processor);

void ApplyLinkPreviewDraft(
	not_null<const HistoryView::Controls::WebpageProcessor*> processor,
	Data::WebPageDraft &draft,
	Data::WebPageDraft &current);
[[nodiscard]] Data::WebPageDraft LinkPreviewDraft(
	not_null<const HistoryView::Controls::WebpageProcessor*> processor,
	Data::WebPageDraft draft);
[[nodiscard]] bool SkipAutoLinkPreview(
	not_null<HistoryView::Controls::WebpageProcessor*> processor);
void PreviewRewrittenLinks(
	not_null<Ui::InputField*> field,
	const base::flat_map<QString, QString> &rewritten);

struct CustomLinkPreviewArgs {
	std::shared_ptr<Ui::Show> show;
	std::shared_ptr<HistoryView::Controls::WebpageResolver> resolver;
	QString text;
	const std::vector<MessageLinkRange> *links = nullptr;
	QString link;
	Data::WebPageDraft webpage;
	Fn<void(const QString &link, WebPageData *page)> performSwitch;
	Fn<void(const QString &link, bool force)> requestAndSwitch;
	Fn<void(Data::WebPageDraft webpage)> finish;
};

void AddCustomLinkPreviewButtons(
	not_null<Ui::VerticalLayout*> container,
	CustomLinkPreviewArgs &&args);

struct AddLinkPreviewArgs {
	not_null<Ui::InputField*> field;
	std::shared_ptr<ChatHelpers::Show> show;
	Fn<HistoryView::Controls::WebpageProcessor*()> processor;
	Fn<FullMsgId()> editing;
};

void SetupAddLinkPreview(AddLinkPreviewArgs &&args);

} // namespace Tele
