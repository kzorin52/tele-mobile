#include "tele/mobile/mobile_translate.h"

#include "base/weak_ptr.h"
#include "lang/translate_mtproto_provider.h"
#include "translate_provider.h"

namespace Tele::Mobile {
namespace {

using Request = Ui::TranslateProviderRequest;
using Result = Ui::TranslateProviderResult;

class Provider final
	: public Ui::TranslateProvider
	, public base::has_weak_ptr {
public:
	Provider(
		not_null<Main::Session*> session,
		std::unique_ptr<Ui::TranslateProvider> local)
	: _local(std::move(local))
	, _server(Ui::CreateMTProtoTranslateProvider(session)) {
	}

	bool supportsMessageId() const override {
		return true;
	}

	void request(
			Request request,
			LanguageId to,
			Fn<void(Result)> done) override {
		requestBatch({ std::move(request) }, to, [=](int, Result result) {
			done(std::move(result));
		}, [] {});
	}

	void requestBatch(
			std::vector<Request> requests,
			const LanguageId &to,
			Fn<void(int, Result)> doneOne,
			Fn<void()> doneAll) override {
		struct State {
			std::vector<Request> requests;
			std::vector<int> failed;
		};
		const auto state = std::make_shared<State>();
		state->requests = std::move(requests);
		_local->requestBatch(state->requests, to, [=](int i, Result result) {
			if (result.text) {
				doneOne(i, std::move(result));
			} else {
				state->failed.push_back(i);
			}
		}, crl::guard(this, [=] {
			auto left = std::vector<Request>();
			left.reserve(state->failed.size());
			for (const auto i : state->failed) {
				left.push_back(std::move(state->requests[i]));
			}
			_server->requestBatch(std::move(left), to, [=](
					int i,
					Result result) {
				doneOne(state->failed[i], std::move(result));
			}, doneAll);
		}));
	}

private:
	const std::unique_ptr<Ui::TranslateProvider> _local;
	const std::unique_ptr<Ui::TranslateProvider> _server;

};

} // namespace

std::unique_ptr<Ui::TranslateProvider> WithServerTranslation(
		not_null<Main::Session*> session,
		std::unique_ptr<Ui::TranslateProvider> local) {
	return std::make_unique<Provider>(session, std::move(local));
}

} // namespace Tele::Mobile
