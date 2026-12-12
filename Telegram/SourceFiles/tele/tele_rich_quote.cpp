#include "tele/tele_rich_quote.h"

#include "api/api_transcribes.h"
#include "apiwrap.h"
#include "base/qt/qt_key_modifiers.h"
#include "data/data_peer.h"
#include "data/data_premium_limits.h"
#include "data/data_session.h"
#include "data/stickers/data_custom_emoji.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_list_widget.h"
#include "history/view/history_view_transcribe_button.h"
#include "history/view/media/history_view_document.h"
#include "iv/editor/iv_editor_clipboard.h"
#include "iv/editor/iv_editor_page_blocks.h"
#include "iv/editor/iv_editor_page_table_grid.h"
#include "iv/editor/iv_editor_session.h"
#include "iv/editor/iv_editor_window.h"
#include "iv/iv_rich_page_quote.h"
#include "iv/iv_rich_page_quote_builder.h"
#include "iv/markdown/iv_markdown_prepare_links.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "media/player/media_player_float.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "ui/delayed_activation.h"
#include "ui/effects/voice_once_particles.h"
#include "ui/text/text_entity.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"

#include <algorithm>
#include <array>
#include <span>

#include <QtCore/QMimeData>
#include <QtWidgets/QApplication>

namespace Tele {
namespace {

using Block = Iv::RichPage::Block;

struct Pending {
	FullMsgId itemId;
	QuoteRequest request;
};

[[nodiscard]] std::optional<Pending> &PendingQuote() {
	static auto result = std::optional<Pending>();
	return result;
}

[[nodiscard]] base::flat_map<not_null<History*>, FullMsgId> &QuoteReplies() {
	static auto result = base::flat_map<not_null<History*>, FullMsgId>();
	return result;
}

void DropUneditable(std::vector<Block> &blocks, bool &dropped) {
	for (auto &block : blocks) {
		DropUneditable(block.blocks, dropped);
		for (auto &item : block.listItems) {
			DropUneditable(item.blocks, dropped);
		}
	}
	const auto from = ranges::remove_if(blocks, [](const Block &block) {
		return !Iv::Editor::CanEditBlock(block);
	});
	if (from != end(blocks)) {
		dropped = true;
		blocks.erase(from, end(blocks));
	}
}

void Truncate(TextWithEntities &text, int limit) {
	if (text.text.size() <= limit) {
		return;
	}
	auto length = limit - 1;
	if (text.text.at(length - 1).isHighSurrogate()) {
		--length;
	}
	text.text = text.text.left(length) + QChar(0x2026);
	auto &entities = text.entities;
	for (auto i = entities.begin(); i != entities.end();) {
		const auto from = i->offset();
		const auto till = from + i->length();
		const auto atomic = (i->type() == EntityType::CustomEmoji)
			|| (i->type() == EntityType::MentionName)
			|| (i->type() == EntityType::CustomUrl);
		if (from >= length || (till > length && atomic)) {
			i = entities.erase(i);
			continue;
		} else if (till > length) {
			i->shrinkFromRight(till - length);
		}
		++i;
	}
}

void WrapInQuotes(TextWithEntities &text) {
	auto quotes = EntitiesInText();
	const auto add = [&](int from, int till) {
		while (from < till && text.text.at(from) == QChar('\n')) {
			++from;
		}
		while (till > from && text.text.at(till - 1) == QChar('\n')) {
			--till;
		}
		if (from < till) {
			quotes.push_back(
				EntityInText(EntityType::Blockquote, from, till - from));
		}
	};
	auto from = 0;
	for (const auto &entity : text.entities) {
		if (entity.type() == EntityType::Pre) {
			add(from, entity.offset());
			from = std::max(from, entity.offset() + entity.length());
		}
	}
	add(from, int(text.text.size()));
	quotes.append(std::move(text.entities));
	std::stable_sort(
		quotes.begin(),
		quotes.end(),
		[](const EntityInText &a, const EntityInText &b) {
			return a.offset() < b.offset();
		});
	text.entities = std::move(quotes);
}

void OpenFocused(
		const Fn<void(std::shared_ptr<QMimeData>)> &open,
		std::shared_ptr<QMimeData> data) {
	const auto popup = QApplication::activePopupWidget();
	if (const auto menu = dynamic_cast<Ui::PopupMenu*>(popup)) {
		menu->hideMenu(true);
	}
	Ui::PreventDelayedActivation();
	const auto editors = [] {
		auto result = std::vector<QPointer<QWidget>>();
		for (const auto widget : QApplication::topLevelWidgets()) {
			if (dynamic_cast<Iv::Editor::Window*>(widget)) {
				result.push_back(widget);
			}
		}
		return result;
	};
	const auto before = editors();
	open(std::move(data));
	for (const auto &window : editors()) {
		if (ranges::contains(before, window)) {
			continue;
		}
		crl::on_main(window.data(), [=] {
			if (window && window->isVisible()) {
				window->raise();
				window->activateWindow();
			}
		});
	}
}

[[nodiscard]] TextWithEntities Flatten(const Iv::RichPageBlocksSlice &slice) {
	auto page = Iv::RichPage();
	page.blocks = slice.blocks;
	page.rtl = slice.rtl;
	return Iv::FlattenRichPageToSimpleText(page);
}

void StripEntities(not_null<History*> history, TextWithEntities &quoted) {
	const auto customEmoji = history->session().premium()
		|| Data::AllowEmojiWithoutPremium(history->peer);
	quoted.entities.erase(ranges::remove_if(quoted.entities, [&](
			const EntityInText &entity) {
		const auto type = entity.type();
		return (type == EntityType::Blockquote)
			|| (!customEmoji && type == EntityType::CustomEmoji);
	}), quoted.entities.end());
}

[[nodiscard]] std::shared_ptr<QMimeData> QuoteMime(
		std::vector<Block> blocks,
		const QString &credit) {
	auto quote = Block();
	quote.kind = Iv::RichPage::BlockKind::Quote;
	quote.blocks = std::move(blocks);
	if (!credit.isEmpty()) {
		quote.caption.text = TextWithEntities{ credit };
	}
	auto data = Iv::Editor::ClipboardBlockData();
	data.blocks.push_back(std::move(quote));
	data.blocks.push_back(Iv::Editor::MakeParagraphBlock());
	auto mime = Iv::Editor::MimeDataFromClipboardData(
		Iv::Editor::ClipboardData(std::move(data)));
	return std::shared_ptr<QMimeData>(mime.release());
}

void InsertPlain(
		not_null<History*> history,
		TextWithEntities quoted,
		not_null<Ui::InputField*> field) {
	const auto session = &history->session();
	StripEntities(history, quoted);
	const auto own = field->getTextWithTags();
	const auto limit = Data::PremiumLimits(session).messageLengthCurrent();
	const auto available = limit
		- (own.text.isEmpty() ? 0 : int(own.text.size()) + 1);
	if (available < 2 || quoted.empty()) {
		return;
	}
	Truncate(quoted, available);
	WrapInQuotes(quoted);
	auto result = TextWithTags{
		quoted.text,
		TextUtilities::ConvertEntitiesToTextTags(quoted.entities),
	};
	result.text.append(QChar('\n'));
	const auto cursor = int(result.text.size());
	for (auto tag : own.tags) {
		tag.offset += cursor;
		result.tags.push_back(std::move(tag));
	}
	result.text.append(own.text);
	field->setTextWithTags(result, Ui::InputField::HistoryAction::NewEntry);
	field->setCursorPosition(cursor);
	field->ensureCursorVisible();
	field->setFocus();
}

void AppendToField(
		not_null<History*> history,
		not_null<Ui::InputField*> field,
		TextWithEntities quoted,
		const QString &credit) {
	StripEntities(history, quoted);
	if (quoted.empty()) {
		return;
	}
	const auto own = field->getTextWithTags();
	const auto separator = own.text.isEmpty() ? 0 : 2;
	const auto prefix = credit.isEmpty() ? 0 : int(credit.size()) + 1;
	const auto limit = Data::PremiumLimits(
		&history->session()).messageLengthCurrent();
	const auto available = limit
		- int(own.text.size())
		- separator
		- prefix
		- 1;
	if (available < 2) {
		return;
	}
	Truncate(quoted, available);
	if (prefix) {
		auto credited = TextWithEntities{ credit + QChar('\n') };
		credited.entities.push_back(
			EntityInText(EntityType::Bold, 0, int(credit.size())));
		for (auto entity : quoted.entities) {
			entity.shiftRight(prefix);
			credited.entities.push_back(std::move(entity));
		}
		credited.text.append(quoted.text);
		quoted = std::move(credited);
	}
	WrapInQuotes(quoted);
	auto result = own;
	if (separator) {
		result.text.append(u"\n\n"_q);
	}
	const auto shift = int(result.text.size());
	for (auto tag : TextUtilities::ConvertEntitiesToTextTags(
			quoted.entities)) {
		tag.offset += shift;
		result.tags.push_back(std::move(tag));
	}
	result.text.append(quoted.text);
	result.text.append(QChar('\n'));
	field->setTextWithTags(result, Ui::InputField::HistoryAction::NewEntry);
	field->setCursorPosition(int(result.text.size()));
	field->ensureCursorVisible();
	field->setFocus();
}

void AppendToEditor(
		const MultiQuoteCompose &compose,
		std::vector<Block> blocks,
		const QString &credit) {
	auto dropped = false;
	DropUneditable(blocks, dropped);
	if (dropped) {
		ShowTeleToast(
			compose.field->window(),
			Lower(u"Some blocks can't be quoted and were left out"_q));
	}
	if (!blocks.empty()) {
		OpenFocused(compose.rich, QuoteMime(std::move(blocks), credit));
	}
}

[[nodiscard]] TextWithEntities TranscriptionQuote(
		not_null<HistoryView::Element*> view,
		TextSelection selection) {
	const auto document = dynamic_cast<HistoryView::Document*>(
		view->media());
	const auto voice = document
		? document->Get<HistoryDocumentVoice>()
		: nullptr;
	if (!voice || selection == FullSelection) {
		return {};
	}
	const auto item = view->data();
	const auto mediaBefore = (item->invertMedia() && !item->emptyText())
		? !document->aboveTextByDefault()
		: document->aboveTextByDefault();
	if (view->hasVisibleText() && !mediaBefore) {
		return {};
	}
	const auto length = voice->transcribeText.length();
	if (selection.empty() || selection.from >= length) {
		return {};
	}
	const auto &entry = item->history()->session().api().transcribes().entry(
		item);
	if (!entry.shown
		|| entry.failed
		|| entry.toolong
		|| entry.pending
		|| entry.requestId) {
		return {};
	}
	selection.to = uint16(std::min(int(selection.to), int(length)));
	auto result = voice->transcribeText.toTextWithEntities(selection);
	result.entities.clear();
	return result;
}

[[nodiscard]] const Block *LeadingRichQuoteBlock(const Iv::RichPage &page) {
	if (page.blocks.empty()) {
		return nullptr;
	}
	const auto &block = page.blocks.front();
	return (block.kind == Iv::RichPage::BlockKind::Quote
		&& block.anchorId.isEmpty()
		&& block.text.anchorId.isEmpty()
		&& block.text.anchorIds.empty()
		&& block.caption == Iv::RichPage::RichText()
		&& !block.pullquote
		&& (block.blocks.empty() || block.text.text.empty()))
		? &block
		: nullptr;
}

[[nodiscard]] bool IsPlainQuoteParagraph(const Block &block) {
	return (block.kind == Iv::RichPage::BlockKind::Paragraph)
		&& block.anchorId.isEmpty()
		&& block.text.anchorId.isEmpty()
		&& block.text.anchorIds.empty()
		&& !block.text.text.empty();
}

[[nodiscard]] TextWithEntities LeadingRichQuoteText(const Block &block) {
	if (block.blocks.empty()) {
		return block.text.text;
	}
	auto result = TextWithEntities();
	for (const auto &child : block.blocks) {
		if (!IsPlainQuoteParagraph(child)) {
			return {};
		}
		if (!result.empty()) {
			result.append(QChar('\n'));
		}
		result.append(child.text.text);
	}
	return result;
}

using BlockKind = Iv::RichPage::BlockKind;
using RichText = Iv::RichPage::RichText;
using BlockPath = Iv::Markdown::PreparedEditBlockPath;
using ContainerKind = Iv::Markdown::PreparedEditBlockContainerKind;

struct SliceEdge {
	bool first = false;
	bool last = false;
};

// Native history copy uses Ui::Text::Mid on directly addressed boundary
// leaves. Count distinct offsets, not just distinct resulting text.
[[nodiscard]] int TrimmedTextMatches(
		const RichText &source,
		const RichText &quote,
		SliceEdge edge) {
	if (source.anchorId != quote.anchorId
		|| source.anchorIds != quote.anchorIds) {
		return 0;
	}
	const auto from = QStringView(source.text.text);
	const auto text = QStringView(quote.text.text);
	const auto plain = source.text.entities.empty();
	if (text.isEmpty()
		|| text.size() >= from.size()
		|| (plain && !quote.text.entities.empty())) {
		return 0;
	}
	const auto last = from.size() - text.size();
	const auto min = edge.last ? 0 : last;
	const auto max = edge.first ? last : 0;
	auto result = 0;
	for (auto i = min; i <= max;) {
		const auto offset = from.indexOf(text, i);
		if (offset < 0 || offset > max) {
			break;
		}
		const auto till = offset + text.size();
		if ((offset == 0 || !from.at(offset).isLowSurrogate())
			&& (till == from.size() || !from.at(till).isLowSurrogate())
			&& (plain
				|| Ui::Text::Mid(source.text, int(offset), int(text.size()))
					== quote.text)
			&& ++result == 2) {
			break;
		}
		i = offset + 1;
	}
	return result;
}

[[nodiscard]] int ListItemMatches(
		const Iv::RichPage::ListItem &source,
		const Iv::RichPage::ListItem &quote,
		SliceEdge edge) {
	if (source.taskState != quote.taskState
		|| source.number != quote.number
		|| source.anchorId != quote.anchorId
		|| source.blocks != quote.blocks) {
		return 0;
	}
	return (source.text == quote.text)
		? 1
		: TrimmedTextMatches(source.text, quote.text, edge);
}

[[nodiscard]] int ListMatches(
		const Block &source,
		const Block &quote,
		SliceEdge edge) {
	// In the parsed model a list's only variable data besides its
	// anchor and numbering is the item vector. Preserve original numbering,
	// exactly as the history selection copier does when erasing edge items.
	if (source.listKind != quote.listKind
		|| source.orderedList != quote.orderedList
		|| source.anchorId != quote.anchorId) {
		return 0;
	}
	const auto size = int(quote.listItems.size());
	const auto last = int(source.listItems.size()) - size;
	if (!size || last < 0) {
		return 0;
	}
	auto result = 0;
	for (auto i = (edge.last ? 0 : last), end = (edge.first ? last : 0);
			i <= end;
			++i) {
		auto matches = 1;
		for (auto j = 0; j != size; ++j) {
			const auto count = ListItemMatches(
				source.listItems[i + j],
				quote.listItems[j],
				{ edge.first && j == 0, edge.last && j == size - 1 });
			if (!count) {
				matches = 0;
				break;
			}
			matches = std::max(matches, count);
		}
		result += matches;
		if (result >= 2) {
			return 2;
		}
	}
	return result;
}

[[nodiscard]] int BoundaryBlockMatches(
		const Block &source,
		const Block &quote,
		SliceEdge edge) {
	if (source.kind != quote.kind) {
		return 0;
	}
	if (source.kind == BlockKind::List && !quote.listItems.empty()) {
		return ListMatches(source, quote, edge);
	}
	if (source == quote) {
		return 1;
	}
	const auto text = [&] {
		switch (source.kind) {
		case BlockKind::Heading:
		case BlockKind::Paragraph:
		case BlockKind::Footer:
		case BlockKind::Code:
		case BlockKind::Thinking:
		case BlockKind::Details:
		case BlockKind::Table:
			return true;
		case BlockKind::Quote:
			return source.blocks.empty() && !source.collapsed;
		default:
			return false;
		}
	}();
	const auto caption = [&] {
		switch (source.kind) {
		case BlockKind::Quote:
			return !source.collapsed;
		case BlockKind::Photo:
		case BlockKind::Video:
		case BlockKind::Audio:
		case BlockKind::File:
		case BlockKind::GroupedMedia:
		case BlockKind::Map:
			return true;
		default:
			return false;
		}
	}();
	const auto trimText = (source.text != quote.text);
	const auto trimCaption = (source.caption != quote.caption);
	if ((!trimText && !trimCaption)
		|| (trimText && !text)
		|| (trimCaption && !caption)
		|| (trimText && trimCaption && (!edge.first || !edge.last))) {
		return 0;
	}
	const auto textCount = trimText
		? TrimmedTextMatches(
			source.text,
			quote.text,
			{ edge.first, edge.last && !trimCaption })
		: 1;
	const auto captionCount = trimCaption
		? TrimmedTextMatches(
			source.caption,
			quote.caption,
			{ edge.first && !trimText, edge.last })
		: 1;
	if (!textCount || !captionCount || source.anchorId != quote.anchorId) {
		return 0;
	}
	// Compare canonical metadata and children without cloning tables or
	// nested blocks merely to replace their directly addressed text.
	const auto metadataMatches = [&] {
		switch (source.kind) {
		case BlockKind::Quote:
			return (source.pullquote == quote.pullquote)
				&& (source.collapsed == quote.collapsed)
				&& (source.blocks == quote.blocks);
		case BlockKind::Details:
			return (source.open == quote.open)
				&& (source.blocks == quote.blocks);
		case BlockKind::Table:
			return (source.bordered == quote.bordered)
				&& (source.striped == quote.striped)
				&& (source.compact == quote.compact)
				&& (source.tableRows == quote.tableRows);
		case BlockKind::GroupedMedia:
			return (source.mediaIntent == quote.mediaIntent)
				&& (source.mediaItems == quote.mediaItems);
		default: {
			auto trimmed = source;
			trimmed.text = quote.text;
			trimmed.caption = quote.caption;
			return trimmed == quote;
		}
		}
	}();
	return metadataMatches ? std::max(textCount, captionCount) : 0;
}

using TableCell = Iv::RichPage::TableCell;
using GridCell = Iv::Editor::TableGridCellReference;

struct CellRange {
	int rowFrom;
	int rowTill;
	int columnFrom;
	int columnTill;

	friend bool operator==(const CellRange &, const CellRange &) = default;
};

[[nodiscard]] CellRange CellBounds(const GridCell &cell) {
	return { cell.rowFrom, cell.rowTill, cell.columnFrom, cell.columnTill };
}

void IncludeCell(CellRange &range, const GridCell &cell) {
	range.rowFrom = std::min(range.rowFrom, cell.rowFrom);
	range.rowTill = std::max(range.rowTill, cell.rowTill);
	range.columnFrom = std::min(range.columnFrom, cell.columnFrom);
	range.columnTill = std::max(range.columnTill, cell.columnTill);
}

[[nodiscard]] const TableCell &SourceCell(
		const Block &source,
		const GridCell &cell) {
	return source.tableRows[cell.rowIndex].cells[cell.cellIndex];
}

[[nodiscard]] bool CopiedCellEquals(
		const Block &source,
		const GridCell &cell,
		const TableCell &quote) {
	const auto &original = SourceCell(source, cell);
	return (cell.rowTill - cell.rowFrom == quote.rowspan)
		&& (cell.columnTill - cell.columnFrom == quote.colspan)
		&& (original.header == quote.header)
		&& (original.alignment == quote.alignment)
		&& (original.verticalAlignment == quote.verticalAlignment)
		&& (original.text == quote.text);
}

[[nodiscard]] bool IsSelectableCellRange(
		std::span<const GridCell> cells,
		const CellRange &range) {
	const auto contains = [&](const GridCell &cell) {
		return Iv::Editor::TableGridCellIntersectsRange(cell, range);
	};
	auto corners = std::array<const GridCell*, 4>();
	auto spans = false;
	for (const auto &cell : cells) {
		if (!contains(cell)) {
			continue;
		}
		if (cell.rowFrom == range.rowFrom) {
			if (cell.columnFrom == range.columnFrom) {
				corners[0] = &cell;
			}
			if (cell.columnTill == range.columnTill) {
				corners[1] = &cell;
			}
		}
		if (cell.rowTill == range.rowTill) {
			if (cell.columnFrom == range.columnFrom) {
				corners[2] = &cell;
			}
			if (cell.columnTill == range.columnTill) {
				corners[3] = &cell;
			}
		}
		spans = spans
			|| (cell.rowTill - cell.rowFrom > 1)
			|| (cell.columnTill - cell.columnFrom > 1);
	}
	const auto opposite = [&](int a, int b) {
		return corners[a] && corners[b] && corners[a] != corners[b];
	};
	if (opposite(0, 3) || opposite(1, 2)) {
		return true;
	} else if (!spans) {
		return false;
	}
	const auto selectsRange = [&](const GridCell &a, const GridCell &b) {
		auto actual = CellBounds(a);
		IncludeCell(actual, b);
		while (actual != range) {
			const auto before = actual;
			for (const auto &cell : cells) {
				if (Iv::Editor::TableGridCellIntersectsRange(cell, actual)) {
					IncludeCell(actual, cell);
				}
			}
			if (actual == before) {
				return false;
			}
		}
		return true;
	};
	// Merged cells can grow a selection past either hit cell.
	for (auto i = size_t(0); i < cells.size(); ++i) {
		if (!contains(cells[i])) {
			continue;
		}
		for (auto j = i + 1; j < cells.size(); ++j) {
			if (contains(cells[j]) && selectsRange(cells[i], cells[j])) {
				return true;
			}
		}
	}
	return false;
}

[[nodiscard]] int TableRangeMatches(
		const Block &source,
		const Block &quote,
		const Iv::Markdown::MarkdownPrepareTableRenderLimits &limits,
		bool skipWholeMatch) {
	// TableCellRangeBlocks preserves the title and table styling, drops
	// anchor/caption, and copies cells with their prepared spans.
	const auto height = int(quote.tableRows.size());
	if (source.kind != BlockKind::Table
		|| !height
		|| height > int(source.tableRows.size())
		|| !quote.anchorId.isEmpty()
		|| quote.caption != RichText()
		|| source.bordered != quote.bordered
		|| source.striped != quote.striped
		|| source.compact != quote.compact
		|| source.text != quote.text) {
		return 0;
	}
	const auto &firstRow = quote.tableRows.front().cells;
	if (firstRow.empty()) {
		return 0;
	}
	const auto grid = Iv::Editor::BuildTableGrid(source, limits);
	const auto cells = std::span(grid.cells);
	const auto rowStart = [&](int row) {
		return std::lower_bound(
			cells.begin(),
			cells.end(),
			row,
			[](const GridCell &cell, int row) {
				return cell.rowFrom < row;
			}) - cells.begin();
	};
	auto result = 0;
	for (auto row = 0; row + height <= grid.rowCount; ++row) {
		const auto first = rowStart(row);
		const auto last = rowStart(row + height);
		const auto candidates = cells.subspan(first, last - first);
		if (ranges::none_of(candidates, [&](const GridCell &cell) {
			return (cell.rowFrom == row)
				&& CopiedCellEquals(source, cell, firstRow.front());
		})) {
			continue;
		}
		for (auto left = 0; left < grid.columnCount; ++left) {
			for (auto right = left + 1; right <= grid.columnCount; ++right) {
				const auto range = CellRange{ row, row + height, left, right };
				if (skipWholeMatch
					&& range == CellRange{ 0, grid.rowCount, 0, grid.columnCount }) {
					continue;
				}
				auto matches = true;
				auto bounds = std::optional<CellRange>();
				auto index = first;
				for (auto y = 0; y != height && matches; ++y) {
					const auto &expected = quote.tableRows[y].cells;
					auto current = size_t(0);
					for (; index != last && cells[index].rowFrom == row + y;
							++index) {
						const auto &cell = cells[index];
						if (!Iv::Editor::TableGridCellIntersectsRange(cell, range)) {
							continue;
						} else if (current == expected.size()
							|| !CopiedCellEquals(source, cell, expected[current++])) {
							matches = false;
							break;
						}
						if (bounds) {
							IncludeCell(*bounds, cell);
						} else {
							bounds = CellBounds(cell);
						}
					}
					matches = matches && (current == expected.size());
				}
				if (!matches || bounds != range) {
					continue;
				}
				// Spans that begin above the top edge also pull the
				// selection outside this rectangle.
				if (ranges::any_of(cells.first(first), [&](const GridCell &cell) {
					return Iv::Editor::TableGridCellIntersectsRange(cell, range);
				})) {
					continue;
				}
				if (IsSelectableCellRange(candidates, range)
					&& ++result == 2) {
					return result;
				}
			}
		}
	}
	return result;
}

struct StructuralMatches {
	int count = 0;
	std::vector<BlockPath> paths;
};

void FindBlockRanges(
		const std::vector<Block> &blocks,
		std::span<const Block> quote,
		const Iv::Markdown::MarkdownPrepareTableRenderLimits *limits,
		Iv::Markdown::PreparedEditBlockContainerPath &container,
		StructuralMatches &result) {
	const auto size = int(quote.size());
	const auto end = int(blocks.size()) - size;
	for (auto i = 0; i <= end && result.count < 2; ++i) {
		auto count = 1;
		for (auto j = 0; j != size; ++j) {
			const auto edge = SliceEdge{ j == 0, j == size - 1 };
			const auto &block = blocks[i + j];
			const auto &part = quote[j];
			auto matches = (edge.first || edge.last)
				? BoundaryBlockMatches(block, part, edge)
				: int(block == part);
			if (limits && part.kind == BlockKind::Table) {
				matches += TableRangeMatches(block, part, *limits, matches > 0);
			}
			if (!matches) {
				count = 0;
				break;
			}
			count = std::max(matches, count);
		}
		if (count && !result.count) {
			result.paths.reserve(size);
			for (auto j = 0; j != size; ++j) {
				result.paths.push_back({ .container = container, .index = i + j });
			}
		}
		result.count += count;
	}
	for (auto i = 0; i != int(blocks.size()) && result.count < 2; ++i) {
		const auto &block = blocks[i];
		if (!block.blocks.empty()) {
			container.steps.push_back({ ContainerKind::BlockChildren, i });
			FindBlockRanges(block.blocks, quote, limits, container, result);
			container.steps.pop_back();
		}
		for (auto j = 0; j != int(block.listItems.size()) && result.count < 2; ++j) {
			const auto &children = block.listItems[j].blocks;
			if (!children.empty()) {
				container.steps.push_back({ ContainerKind::ListItemChildren, i, j });
				FindBlockRanges(children, quote, limits, container, result);
				container.steps.pop_back();
			}
		}
	}
}

[[nodiscard]] StructuralMatches FindStructuralMatches(
		const Iv::RichPage &source,
		std::span<const Block> quote,
		not_null<Main::Session*> session) {
	auto result = StructuralMatches();
	const auto includesTable = ranges::any_of(quote, [](const Block &part) {
		return part.kind == BlockKind::Table;
	});
	const auto limits = includesTable
		? std::make_optional(Iv::Markdown::PrepareTableRenderLimitsForRichMessage(
			Iv::ResolveRichMessageLimits(session)))
		: std::nullopt;
	auto container = Iv::Markdown::PreparedEditBlockContainerPath();
	FindBlockRanges(
		source.blocks,
		quote,
		limits ? &*limits : nullptr,
		container,
		result);
	return result;
}

[[nodiscard]] TextWithEntities LeadingTextQuote(
		const TextWithEntities &body,
		int &prefix) {
	const auto first = ranges::find_if(body.entities, [](const auto &entity) {
		return entity.offset() == 0 && entity.type() == EntityType::Blockquote;
	});
	if (first == body.entities.cend()) {
		return {};
	}
	const auto length = first->length();
	if (length <= 0 || length > body.text.size()) {
		return {};
	}
	prefix = length;
	while (prefix < body.text.size() && body.text.at(prefix) == QChar('\n')) {
		++prefix;
	}
	auto result = TextWithEntities{ body.text.left(length) };
	for (const auto &entity : body.entities) {
		if (&entity == &*first || entity.offset() >= prefix) {
			continue;
		} else if (entity.type() == EntityType::Blockquote
			|| entity.offset() + entity.length() > length) {
			return {};
		}
		result.entities.push_back(entity);
	}
	return result;
}

[[nodiscard]] std::shared_ptr<const Iv::RichQuote> MatchTextQuote(
		not_null<Main::Session*> session,
		const Iv::RichPage &page,
		TextWithEntities quoted) {
	const auto model = page.quoteModel.get();
	const auto limit = session->appConfig().quoteLengthMax();
	if (!model
		|| model->partial()
		|| quoted.text.trimmed().isEmpty()
		|| quoted.text.size() > limit) {
		return nullptr;
	}
	const auto &projection = model->projection();
	const auto offset = projection.indexOf(quoted.text);
	if (offset < 0 || projection.indexOf(quoted.text, offset + 1) >= 0) {
		return nullptr;
	}
	const auto built = Iv::BuildRichQuote(session, page, {
		.from = int(offset),
		.till = int(offset + quoted.text.size()),
	}, limit);
	if (!built || built->offset != offset || built->overflown) {
		return nullptr;
	}
	auto quote = Iv::ParseRichQuote(session, built->fragments, built->offset);
	Iv::Markdown::SortEntities(&quoted);
	return (quote && quote->text == quoted) ? std::move(quote) : nullptr;
}

} // namespace

PromotedReplyQuote PromoteReplyQuote(
		not_null<const HistoryItem*> item,
		not_null<const HistoryMessageReply*> reply) {
	if (!PromoteReplyQuotes()) {
		return {};
	}
	const auto &fields = reply->fields();
	const auto source = reply->resolvedMessage.get();
	if (!source
		|| source == item.get()
		|| fields.manualQuote
		|| !fields.quote.empty()
		|| fields.richQuote
		|| fields.todoItemId
		|| !fields.pollOption.isEmpty()
		|| item->groupId()
		|| !item->computeUnavailableReason().isEmpty()
		|| &item->translatedText() != &item->originalText()
		|| &source->translatedText() != &source->originalText()) {
		return {};
	}
	const auto page = source->richPage();
	if (!page
		|| page->part
		|| !source->computeUnavailableReason().isEmpty()
		|| source->translatedRichPage() != page) {
		return {};
	}
	const auto body = item->richPage();
	if (item->translatedRichPage() != body) {
		return {};
	}
	const auto session = &item->history()->session();
	if (!body) {
		auto prefix = 0;
		auto quote = MatchTextQuote(
			session,
			*page,
			LeadingTextQuote(item->originalText(), prefix));
		return quote
			? PromotedReplyQuote{ .quote = std::move(quote), .textPrefix = prefix }
			: PromotedReplyQuote();
	}
	const auto outer = body->part ? nullptr : LeadingRichQuoteBlock(*body);
	if (!outer) {
		return {};
	} else if (outer->blocks.empty()) {
		auto quote = MatchTextQuote(session, *page, outer->text.text);
		return quote
			? PromotedReplyQuote{ .quote = std::move(quote), .richBlock = true }
			: PromotedReplyQuote();
	}
	auto matched = FindStructuralMatches(*page, outer->blocks, session);
	if (matched.count != 1) {
		return {};
	}
	if (auto quote = MatchTextQuote(session, *page, LeadingRichQuoteText(*outer))) {
		return { .quote = std::move(quote), .richBlock = true };
	}
	auto preview = std::make_shared<Iv::RichPage>();
	preview->url = body->url;
	preview->rtl = body->rtl;
	preview->blocks = outer->blocks;
	return {
		.richBlock = true,
		.preview = std::move(preview),
		.sourcePage = page,
		.sourcePaths = std::move(matched.paths),
	};
}

QuoteRequest TakeRichQuote(
		HistoryView::SelectedQuote &quote,
		HistoryView::Element *view,
		const HistoryView::MessageSelection &selection) {
	if (!view) {
		return {};
	} else if (selection.isRichPage()) {
		if (!RichQuote()) {
			return {};
		}
		auto result = QuoteRequest{
			.slice = view->selectedRichBlocks(selection),
		};
		if (!result.empty()) {
			quote = HistoryView::SelectedQuote();
		}
		return result;
	} else if (quote) {
		return {};
	}
	return { .text = TranscriptionQuote(view, selection.flatSelection()) };
}

QuoteRequest TakeRichQuote(
		HistoryView::SelectedQuote &quote,
		not_null<HistoryView::ListWidget*> list,
		const HistoryView::ContextMenuRequest &request) {
	const auto view = request.view;
	if (!view || request.item != view->data()) {
		return {};
	}
	return TakeRichQuote(
		quote,
		view,
		list->getSelectedTextSelection(view->data()));
}

void RequestRichQuote(FullMsgId itemId, QuoteRequest request) {
	if (request.empty()) {
		return;
	}
	PendingQuote() = Pending{ itemId, std::move(request) };
	crl::on_main([] {
		PendingQuote() = std::nullopt;
	});
}

void ApplyRichQuote(
		not_null<History*> history,
		const FullReplyTo &replyTo,
		bool editing,
		RichQuoteCompose compose) {
	auto &pending = PendingQuote();
	if (!pending
		|| pending->itemId != replyTo.messageId
		|| !replyTo.quote.empty()) {
		return;
	}
	auto request = std::move(pending->request);
	pending = std::nullopt;
	if (editing) {
		return;
	} else if (!request.text.empty()) {
		QuoteReplies()[history] = replyTo.messageId;
		InsertPlain(history, std::move(request.text), compose.field);
		return;
	}
	auto &slice = request.slice;
	const auto session = &history->session();
	if (Iv::Editor::CanAuthorRichMessages(session)) {
		auto blocks = slice.blocks;
		auto dropped = false;
		DropUneditable(blocks, dropped);
		if (!blocks.empty()) {
			if (dropped) {
				ShowTeleToast(
					compose.field->window(),
					Lower(u"Some blocks can't be quoted and were left out"_q));
			}
			QuoteReplies()[history] = replyTo.messageId;
			OpenFocused(compose.rich, QuoteMime(std::move(blocks), QString()));
			return;
		}
	}
	QuoteReplies()[history] = replyTo.messageId;
	InsertPlain(history, Flatten(slice), compose.field);
}

bool AppendQuote(
		not_null<History*> history,
		const FullReplyTo &replyTo,
		MultiQuoteCompose compose) {
	if (!MultiQuote() || compose.editing || base::IsCtrlPressed()) {
		return false;
	}
	auto &pending = PendingQuote();
	const auto local = replyTo.quote.empty()
		&& pending
		&& (pending->itemId == replyTo.messageId);
	if (!local && replyTo.quote.empty()) {
		QuoteReplies().remove(history);
		return false;
	}
	const auto &current = compose.current;
	const auto &replies = QuoteReplies();
	const auto i = replies.find(history);
	const auto active = current.messageId
		&& (!current.quote.empty()
			|| (i != end(replies) && i->second == current.messageId));
	const auto item = active
		? history->owner().message(replyTo.messageId)
		: nullptr;
	if (!item) {
		return false;
	}
	const auto request = local
		? base::take(pending)->request
		: QuoteRequest{ .text = replyTo.quote };
	const auto rich = !request.slice.empty();
	const auto credit = (replyTo.messageId != current.messageId)
		? item->author()->name()
		: QString();
	if (compose.editorOpen) {
		AppendToEditor(
			compose,
			(rich
				? request.slice.blocks
				: Iv::SplitTextIntoRichPage(request.text).blocks),
			credit);
	} else {
		AppendToField(
			history,
			compose.field,
			rich ? Flatten(request.slice) : request.text,
			credit);
	}
	return true;
}

} // namespace Tele
