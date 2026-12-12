#pragma once

#include "ui/widgets/fields/input_field.h"

namespace Tele {

enum class LinkRewriteType {
	Domains,
	Pattern,
};

struct LinkRewriteRule {
	bool enabled = true;
	LinkRewriteType type = LinkRewriteType::Domains;
	QStringList from;
	QStringList to;
	bool random = true;
	QString match;
	QString replace;
};

struct LinkRewritePreset {
	QString name;
	LinkRewriteRule rule;
};

[[nodiscard]] std::vector<LinkRewriteRule> ParseLinkRewrites(
	const QString &value);
[[nodiscard]] QString SerializeLinkRewrites(
	const std::vector<LinkRewriteRule> &rules);
[[nodiscard]] std::vector<LinkRewriteRule> LinkRewriteRules();
void SetLinkRewriteRules(const std::vector<LinkRewriteRule> &rules);
[[nodiscard]] rpl::producer<int> LinkRewritesEnabledCountValue();
[[nodiscard]] const std::vector<LinkRewritePreset> &LinkRewritePresets();

[[nodiscard]] std::optional<QString> NormalizeRewriteDomain(
	const QString &value);
[[nodiscard]] QString LinkRewritePatternError(const QString &pattern);
[[nodiscard]] std::optional<QString> RewriteLinkWith(
	const LinkRewriteRule &rule,
	const QString &url);

[[nodiscard]] Ui::InputField::MimeDataHook WithLinkRewrites(
	not_null<Ui::InputField*> field,
	Ui::InputField::MimeDataHook hook);

[[nodiscard]] QString UsernameToLink(const QString &url);

} // namespace Tele
