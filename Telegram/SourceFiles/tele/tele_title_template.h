#pragma once

namespace Tele::Titles {

enum class Mode {
	Title,
	Window,
	Files,
	Stickers,
};

enum class Tick {
	None,
	Minute,
	Second,
};

struct Modifier {
	QString name;
	QString argument;
	int number = 0;
};

struct Token {
	QString text;
	QString name;
	QString format;
	std::vector<Modifier> modifiers;
	std::vector<Token> group;
	bool variable = false;
	bool optional = false;
	bool broken = false;
	bool brief = false;
};

enum class SpanType {
	Variable,
	Invalid,
	Bracket,
};

struct Span {
	int from = 0;
	int till = 0;
	SpanType type = SpanType::Variable;
};

struct Template {
	std::vector<Token> tokens;
	std::vector<Span> spans;
	QStringList errors;
	Tick tick = Tick::None;
	bool label = false;
};

using Resolver = Fn<std::optional<QString>(const Token &token)>;

[[nodiscard]] Template Parse(const QString &source, bool window = false);
[[nodiscard]] Template Parse(const QString &source, Mode mode);
[[nodiscard]] std::optional<QString> Render(
	const std::vector<Token> &tokens,
	const Resolver &resolve,
	bool optional = false);
[[nodiscard]] QString Compact(const QString &number);
[[nodiscard]] QString HashBuilds(const QString &source);

} // namespace Tele::Titles
