#include "tele/tele_translate_out.h"

#include "api/api_text_entities.h"
#include "chat_helpers/compose/compose_show.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "menu/menu_send_details.h"
#include "mtproto/mtproto_response.h"
#include "mtproto/sender.h"
#include "spellcheck/spellcheck_types.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_apply.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "ui/boxes/choose_language_box.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_entity.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_menu_icons.h"

#include <QtWidgets/QMenu>

namespace Tele {
namespace {

struct Selection {
	int from = 0;
	int till = 0;
};

void AppendPart(TextWithTags &to, const TextWithTags &part) {
	const auto shift = int(to.text.size());
	to.text.append(part.text);
	for (auto tag : part.tags) {
		tag.offset += shift;
		to.tags.push_back(std::move(tag));
	}
}

class Translator final : public QObject {
public:
	Translator(
		not_null<Ui::InputField*> field,
		std::shared_ptr<ChatHelpers::Show> show);

	[[nodiscard]] bool available() const;
	[[nodiscard]] std::optional<Selection> selection() const;
	void choose(std::optional<Selection> selection = std::nullopt);

private:
	void translate(LanguageId to, std::optional<Selection> selection);
	void apply(
		const QString &original,
		TextWithEntities result,
		std::optional<Selection> selection);
	void fail(const QString &original);

	const not_null<Ui::InputField*> _field;
	const std::shared_ptr<ChatHelpers::Show> _show;
	MTP::Sender _api;
	mtpRequestId _requestId = 0;

};

Translator::Translator(
	not_null<Ui::InputField*> field,
	std::shared_ptr<ChatHelpers::Show> show)
: QObject(field)
, _field(field)
, _show(std::move(show))
, _api(&_show->session().mtp()) {
}

bool Translator::available() const {
	return TranslateOut() && !_field->getLastText().trimmed().isEmpty();
}

std::optional<Selection> Translator::selection() const {
	const auto cursor = _field->textCursor();
	if (!cursor.hasSelection()) {
		return std::nullopt;
	}
	const auto result = Selection{
		.from = cursor.selectionStart(),
		.till = cursor.selectionEnd(),
	};
	return _field->getTextWithTagsPart(result.from, result.till)
		.text.trimmed().isEmpty()
		? std::nullopt
		: std::make_optional(result);
}

void Translator::choose(std::optional<Selection> selection) {
	const auto saved = LanguageId::FromName(TranslateOutTo());
	auto selected = std::vector<LanguageId>();
	if (saved) {
		selected.push_back(saved);
	}
	const auto weak = QPointer<Translator>(this);
	_show->showBox(Box(
		Ui::ChooseLanguageBox,
		tr::lng_translate_menu_to() | rpl::map(Lower),
		[=](std::vector<LanguageId> ids) {
			if (ids.empty()) {
				return;
			}
			SetTranslateOutTo(ids.front().name());
			if (weak) {
				weak->translate(ids.front(), selection);
			}
		},
		std::move(selected),
		false,
		nullptr));
}

void Translator::translate(
		LanguageId to,
		std::optional<Selection> selection) {
	using Flag = MTPmessages_TranslateText::Flag;
	if (!available()) {
		return;
	}
	const auto original = _field->getLastText();
	const auto text = selection
		? _field->getTextWithTagsPart(selection->from, selection->till)
		: _field->getTextWithAppliedMarkdown();
	const auto session = &_show->session();
	_api.request(base::take(_requestId)).cancel();
	_requestId = _api.request(MTPmessages_TranslateText(
		MTP_flags(Flag::f_text),
		MTP_inputPeerEmpty(),
		MTPVector<MTPint>(),
		MTP_vector<MTPTextWithEntities>(1, MTP_textWithEntities(
			MTP_string(text.text),
			Api::EntitiesToMTP(
				session,
				TextUtilities::ConvertTextTagsToEntities(text.tags),
				Api::ConvertOption::SkipLocal))),
		MTP_string(to.twoLetterCode()),
		MTPstring()
	)).done([=](const MTPmessages_TranslatedText &result) {
		_requestId = 0;
		const auto &list = result.data().vresult().v;
		if (list.isEmpty()) {
			fail(original);
			return;
		}
		apply(
			original,
			Api::ParseTextWithEntities(session, list.front()),
			selection);
	}).fail([=](const MTP::Error &error) {
		_requestId = 0;
		if (!MTP::IgnoreError(error)) {
			fail(original);
		}
	}).send();
}

void Translator::apply(
		const QString &original,
		TextWithEntities result,
		std::optional<Selection> selection) {
	if (_field->getLastText() != original) {
		return;
	} else if (result.text.trimmed().isEmpty()) {
		fail(original);
		return;
	}
	const auto translated = TextWithTags{
		result.text,
		TextUtilities::ConvertEntitiesToTextTags(result.entities),
	};
	if (!selection) {
		_field->setTextWithTags(
			translated,
			Ui::InputField::HistoryAction::NewEntry);
		_field->setCursorPosition(_field->getLastText().size());
		_field->setFocus();
		return;
	}
	auto combined = _field->getTextWithTagsPart(0, selection->from);
	const auto start = int(combined.text.size());
	AppendPart(combined, translated);
	const auto end = int(combined.text.size());
	AppendPart(combined, _field->getTextWithTagsPart(selection->till, -1));
	_field->setTextWithTags(
		combined,
		Ui::InputField::HistoryAction::NewEntry);
	auto cursor = _field->textCursor();
	cursor.setPosition(start);
	cursor.setPosition(end, QTextCursor::KeepAnchor);
	_field->setTextCursor(cursor);
	_field->setFocus();
}

void Translator::fail(const QString &original) {
	if (_field->getLastText() == original) {
		ShowTeleToast(_show, LowerOnly(tr::lng_translate_box_error(tr::now)));
	}
}

[[nodiscard]] Translator *FindTranslator(not_null<Ui::InputField*> field) {
	for (const auto child : field->children()) {
		if (const auto translator = dynamic_cast<Translator*>(child)) {
			return translator;
		}
	}
	return nullptr;
}

[[nodiscard]] QString MenuText() {
	return Lower(u"Translate\u2026"_q);
}

} // namespace

void SetupTranslateOut(
		not_null<Ui::InputField*> field,
		std::shared_ptr<ChatHelpers::Show> show) {
	const auto translator = new Translator(field, std::move(show));
	SetupFieldMenuLayout(field);
	field->addContextMenuHook([=](Ui::InputField::ContextMenuRequest request) {
		if (!translator->available()) {
			return;
		}
		const auto selection = translator->selection();
		request.menu->addSeparator();
		const auto action = request.menu->addAction(selection
			? Lower(u"Translate selection\u2026"_q)
			: MenuText());
		QObject::connect(action, &QAction::triggered, translator, [=] {
			translator->choose(selection);
		});
	});
}

void TranslateOutMenu(
		not_null<Ui::InputField*> field,
		SendMenu::Details &details) {
	const auto translator = FindTranslator(field);
	if (!translator || !translator->available()) {
		return;
	}
	const auto weak = QPointer<Translator>(translator);
	const auto previous = details.teleMenu;
	details.teleMenu = [=](not_null<Ui::PopupMenu*> menu) {
		if (previous) {
			previous(menu);
		}
		if (weak) {
			menu->addAction(
				MenuText(),
				crl::guard(weak.data(), [=] { weak->choose(); }),
				&st::menuIconTranslate);
		}
	};
}

} // namespace Tele
