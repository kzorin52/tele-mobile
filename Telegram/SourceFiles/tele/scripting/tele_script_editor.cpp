#include "tele/scripting/tele_script_editor.h"

#include "lang/lang_keys.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/tele_lowercase.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#ifdef DESKTOP_APP_MOBILE
#include "ui/platform/mobile/ui_text_input_mobile.h"
#endif // DESKTOP_APP_MOBILE
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>
#include <QtGui/QTextBlock>
#include <QtWidgets/QTextEdit>

namespace Tele::Scripting {
namespace {

constexpr auto kMaxEditable = qint64(1024 * 1024);
constexpr auto kMaxListed = 100;
constexpr auto kTabSpaces = 2;

constexpr auto kTemplate = R"ts(import { defineScript } from 'tele'

export default defineScript({
  name: '%1',
  version: '1.0.0',
  grants: [],
  setup(tg) {
    tg.toast('hello from %1')
  },
})
)ts";

[[nodiscard]] bool Editable(const QString &name) {
	const auto extension = QFileInfo(name).suffix().toLower();
	return ranges::contains(std::array{
		u"ts"_q,
		u"mts"_q,
		u"js"_q,
		u"mjs"_q,
		u"json"_q,
		u"html"_q,
		u"css"_q,
		u"md"_q,
		u"txt"_q,
	}, extension);
}

[[nodiscard]] QString PlainPunctuation(QString text) {
	return text.replace(QChar(0x2018), '\''
	).replace(QChar(0x2019), '\''
	).replace(QChar(0x201C), '"'
	).replace(QChar(0x201D), '"'
	).replace(QChar(0x2013), u"--"_q
	).replace(QChar(0x2014), u"--"_q
	).replace(QChar(0x2026), u"..."_q);
}

class CodeEdit final : public QTextEdit {
public:
	explicit CodeEdit(QWidget *parent);

	[[nodiscard]] QString code() const;
	void setCode(const QString &code);

protected:
	void keyPressEvent(QKeyEvent *e) override;
	void inputMethodEvent(QInputMethodEvent *e) override;

private:
	void refreshColors();
	void breakLine();

	rpl::lifetime _lifetime;

};

CodeEdit::CodeEdit(QWidget *parent) : QTextEdit(parent) {
	setAcceptRichText(false);
	setFrameStyle(QFrame::NoFrame);
	setFont(st::normalFont->monospace()->f);
	setInputMethodHints(Qt::ImhMultiLine
		| Qt::ImhNoAutoUppercase
		| Qt::ImhNoPredictiveText);
	setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	document()->setDocumentMargin(st::boxRowPadding.left() / 2);
#ifdef DESKTOP_APP_MOBILE
	Ui::Platform::TrackTextInputPosition(this);
	Ui::Platform::SetupTextEditTouch(this);
#endif // DESKTOP_APP_MOBILE
	refreshColors();
	style::PaletteChanged() | rpl::on_next([=] {
		refreshColors();
	}, _lifetime);
}

void CodeEdit::refreshColors() {
	auto colors = palette();
	colors.setColor(QPalette::Base, st::windowBg->c);
	colors.setColor(QPalette::Text, st::windowFg->c);
	colors.setColor(QPalette::Highlight, st::msgInBgSelected->c);
	colors.setColor(QPalette::HighlightedText, st::historyTextInFgSelected->c);
	setPalette(colors);
}

QString CodeEdit::code() const {
	auto result = document()->toRawText();
	result.replace(QChar::ParagraphSeparator, QChar('\n'));
	return result;
}

void CodeEdit::setCode(const QString &code) {
	setPlainText(code);
	document()->setModified(false);
}

void CodeEdit::breakLine() {
	auto cursor = textCursor();
	const auto line = cursor.block().text().left(cursor.positionInBlock());
	auto indent = 0;
	while (indent < line.size()
		&& (line[indent] == ' ' || line[indent] == '\t')) {
		++indent;
	}
	cursor.beginEditBlock();
	cursor.insertBlock();
	cursor.insertText(line.left(indent));
	cursor.endEditBlock();
	setTextCursor(cursor);
	ensureCursorVisible();
}

void CodeEdit::keyPressEvent(QKeyEvent *e) {
	const auto plain = !(e->modifiers()
		& (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
	if (plain && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)) {
		breakLine();
	} else if (plain && e->key() == Qt::Key_Tab) {
		insertPlainText(QString(kTabSpaces, ' '));
	} else if (const auto text = PlainPunctuation(e->text())
		; plain && text != e->text()) {
		insertPlainText(text);
	} else {
		QTextEdit::keyPressEvent(e);
	}
}

void CodeEdit::inputMethodEvent(QInputMethodEvent *e) {
	if (e->commitString() == u"\n"_q) {
		breakLine();
		return;
	}
	auto plain = QInputMethodEvent(e->preeditString(), e->attributes());
	plain.setCommitString(
		PlainPunctuation(e->commitString()),
		e->replacementStart(),
		e->replacementLength());
	QTextEdit::inputMethodEvent(&plain);
}

} // namespace

ScriptEditor MakeScriptEditor(
		not_null<QWidget*> parent,
		ScriptEditorArgs &&args) {
	auto file = QFile(args.path);
	if (file.size() > kMaxEditable) {
		args.toast(Lower(u"This file is over 1 MB."_q));
		return {};
	} else if (!file.open(QIODevice::ReadOnly)) {
		args.toast(Lower(u"Can't read %1."_q).arg(
			QFileInfo(args.path).fileName()));
		return {};
	}
	const auto source = QString::fromUtf8(file.readAll());
	const auto windows = source.contains(u"\r\n"_q);

	auto result = base::make_unique_q<Ui::RpWidget>(parent);
	const auto raw = result.get();
	const auto edit = Ui::CreateChild<CodeEdit>(raw);
	const auto save = Ui::CreateChild<Ui::RoundButton>(
		raw,
		rpl::single(Lower(u"Save"_q)),
		st::defaultBoxButton);
	save->setTextTransform(Ui::RoundButtonTextTransform::NoTransform);
	edit->setCode(windows
		? QString(source).replace(u"\r\n"_q, u"\n"_q)
		: source);
	save->setVisible(false);

	const auto layout = [=] {
		const auto size = raw->size();
		const auto bar = save->isHidden()
			? 0
			: (save->height() + 2 * st::boxRadius);
		edit->setGeometry(0, 0, size.width(), std::max(size.height() - bar, 0));
		save->moveToRight(
			st::boxRadius,
			size.height() - bar + st::boxRadius,
			size.width());
	};
	raw->sizeValue() | rpl::on_next([=] {
		layout();
	}, raw->lifetime());
	raw->paintRequest() | rpl::on_next([=](QRect clip) {
		QPainter(raw).fillRect(clip, st::windowBg);
	}, raw->lifetime());

	const auto changed = [=] {
		return edit->document()->isModified();
	};
	QObject::connect(
		edit->document(),
		&QTextDocument::modificationChanged,
		raw,
		[=](bool modified) {
			save->setVisible(modified);
			layout();
			edit->ensureCursorVisible();
		});

	const auto write = [=, args = std::move(args)] {
		auto code = edit->code();
		if (windows) {
			code.replace('\n', u"\r\n"_q);
		}
		const auto bytes = code.toUtf8();
		auto file = QSaveFile(args.path);
		if (!file.open(QIODevice::WriteOnly)
			|| file.write(bytes) != bytes.size()
			|| !file.commit()) {
			args.toast(Lower(u"Can't write %1."_q).arg(
				QFileInfo(args.path).fileName()));
			return false;
		}
		edit->document()->setModified(false);
		args.saved();
		return true;
	};
	save->setClickedCallback([=] { write(); });
	return {
		.widget = std::move(result),
		.changed = changed,
		.save = write,
	};
}

QStringList ScriptEditorFiles(const QString &root, const QString &entry) {
	auto result = QStringList{ entry };
	auto iterator = QDirIterator(
		root,
		QDir::Files | QDir::NoDotAndDotDot,
		QDirIterator::Subdirectories);
	while (iterator.hasNext() && result.size() < kMaxListed) {
		const auto path = iterator.next();
		const auto relative = QDir(root).relativeFilePath(path);
		const auto skipped = ranges::any_of(
			relative.split('/'),
			[](const QString &part) {
				return part.startsWith('.') || (part == u"node_modules"_q);
			});
		if (!skipped && Editable(path) && path != entry) {
			result.push_back(path);
		}
	}
	return result;
}

void NewScriptBox(
		not_null<Ui::GenericBox*> box,
		Fn<void(const QString &path)> created) {
	box->setTitle(rpl::single(Lower(u"New script"_q)));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Lower(u"Name"_q))));
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	const auto submit = [=] {
		const auto name = field->getLastText().trimmed();
		const auto file = name + u".ts"_q;
		const auto target = ScriptInstallTarget(file);
		const auto unusable = name.isEmpty()
			|| name.startsWith('_')
			|| name.contains('/')
			|| name.contains('\\')
			|| name.contains('\'')
			|| target.isEmpty()
			|| QFileInfo::exists(target);
		if (unusable) {
			field->showError();
			return;
		}
		const auto code = QString::fromUtf8(kTemplate).replace(
			u"%1"_q,
			name);
		const auto error = InstallScript(file, code.toUtf8());
		if (!error.isEmpty()) {
			box->showToast(error);
			return;
		}
		box->closeBox();
		created(target);
	};
	field->submits() | rpl::on_next(submit, field->lifetime());
	box->addButton(rpl::single(Lower(u"Create"_q)), submit);
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

} // namespace Tele::Scripting
