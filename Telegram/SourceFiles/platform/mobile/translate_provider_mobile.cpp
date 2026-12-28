/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/translate_provider_mobile.h"

#include "base/weak_ptr.h"
#include "platform/platform_local_translation.h"

namespace Platform {
namespace {

class TranslateProvider final
	: public Ui::TranslateProvider
	, public base::has_weak_ptr {
public:
	bool supportsMessageId() const override {
		return false;
	}

	void request(
			Ui::TranslateProviderRequest request,
			LanguageId to,
			Fn<void(Ui::TranslateProviderResult)> done) override {
		LocalTranslation::Translate(
			request.text.text,
			to.twoLetterCode(),
			crl::guard(this, [=](std::optional<QString> translated) {
				auto result = Ui::TranslateProviderResult();
				if (translated) {
					result.text = TextWithEntities{ std::move(*translated) };
				} else {
					result.error = Ui::TranslateProviderError::Unknown;
				}
				done(std::move(result));
			}));
	}

};

} // namespace

bool IsTranslateProviderAvailable() {
	return LocalTranslation::IsAvailable();
}

std::unique_ptr<Ui::TranslateProvider> CreateTranslateProvider() {
	return std::make_unique<TranslateProvider>();
}

} // namespace Platform
