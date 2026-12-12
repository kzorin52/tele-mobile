#include "tele/scripting/tele_script_money.h"

#include "base/call_delayed.h"
#include "core/application.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "tele/scripting/tele_script_instance.h"
#include "tele/scripting/tele_script_native.h"
#include "tele/tele_local_password.h"
#include "tele/tele_money_incoming.h"
#include "wallet/wallet_session.h"

namespace Tele::Scripting {
namespace {

constexpr auto kStateTimeout = crl::time(15000);
constexpr auto kChannelShift = std::int64_t(1000000000000);

struct Watcher {
	Instance *owner = nullptr;
	base::weak_ptr<Instance> instance;
	int kept = 0;
	rpl::lifetime lifetime;
};

struct Registry {
	base::flat_map<int, std::unique_ptr<Watcher>> watchers;
	base::flat_set<Instance*> tracked;
	int next = 0;
};

[[nodiscard]] Registry &State() {
	static auto result = Registry();
	return result;
}

[[nodiscard]] std::int64_t MarkedId(PeerId id) {
	return peerIsUser(id)
		? std::int64_t(peerToUser(id).bare)
		: peerIsChat(id)
		? -std::int64_t(peerToChat(id).bare)
		: (-kChannelShift - std::int64_t(peerToChannel(id).bare));
}

[[nodiscard]] bool MoneyOff(not_null<Main::Session*> session) {
	return !session->appConfig().walletAvailable();
}

[[nodiscard]] bool MoneyLocked() {
	return Core::App().passcodeLocked()
		|| LocalPasswordNeeded(LocalPasswordAction::SendingGrams);
}

[[nodiscard]] bool Settled(Wallet::Presence presence) {
	return (presence != Wallet::Presence::Unknown)
		&& (presence != Wallet::Presence::Provisioning);
}

void RemoveOwner(Instance *owner) {
	auto &data = State();
	data.tracked.remove(owner);
	for (auto i = begin(data.watchers); i != end(data.watchers);) {
		if (i->second->owner == owner) {
			i = data.watchers.erase(i);
		} else {
			++i;
		}
	}
}

void Track(not_null<Instance*> instance) {
	auto &data = State();
	const auto raw = instance.get();
	if (data.tracked.contains(raw)) {
		return;
	}
	data.tracked.emplace(raw);
	ScriptLifetime(instance).add([=] {
		RemoveOwner(raw);
	});
}

void ResolveBalance(
		const Pending &pending,
		not_null<Main::Session*> session) {
	if (MoneyOff(session)) {
		Reject(pending, "unsupported", u"Money is off"_q);
		return;
	} else if (MoneyLocked()) {
		Reject(pending, "forbidden", u"Money is locked"_q);
		return;
	}
	auto &wallet = session->wallet();
	const auto ready = (wallet.presenceCurrent() == Wallet::Presence::Ready);
	const auto nano = wallet.balanceNano();
	const auto address = ready ? wallet.addressFriendly() : QString();
	Resolve(pending, [=](JSContext *ctx) {
		if (!ready) {
			return JS_NULL;
		}
		auto result = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, result, "nano", JS_NewBigInt64(ctx, nano));
		JS_SetPropertyStr(ctx, result, "address", NewString(ctx, address));
		return result;
	});
}

[[nodiscard]] JSValue Balance(JSContext *ctx) {
	const auto instance = Permitted(
		ctx,
		Capability::MoneyRead,
		std::string_view(),
		"tg.money.balance");
	if (!instance) {
		return JS_EXCEPTION;
	}
	const auto session = ScriptSession(instance);
	if (MoneyOff(session)) {
		return ThrowTeleError(ctx, "unsupported", u"Money is off"_q);
	} else if (MoneyLocked()) {
		return ThrowTeleError(ctx, "forbidden", u"Money is locked"_q);
	}
	auto [pending, promise] = NewPending(ctx);
	if (JS_IsException(promise)) {
		return promise;
	}
	auto &wallet = session->wallet();
	if (Settled(wallet.presence())) {
		ResolveBalance(pending, session);
		return promise;
	}
	const auto lifetime = std::make_shared<rpl::lifetime>();
	const auto finished = std::make_shared<bool>(false);
	const auto finish = [=] {
		if (!*finished) {
			*finished = true;
			lifetime->destroy();
			ResolveBalance(pending, session);
		}
	};
	wallet.presenceValue(
	) | rpl::filter([](Wallet::Presence presence) {
		return Settled(presence);
	}) | rpl::take(1) | rpl::on_next([=] {
		crl::on_main(session, finish);
	}, *lifetime);
	base::call_delayed(kStateTimeout, session, finish);
	return promise;
}

[[nodiscard]] JSValue Watch(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::MoneyRead,
		std::string_view(),
		"tg.money.onIncoming");
	if (!instance) {
		return JS_EXCEPTION;
	} else if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
		return JS_ThrowTypeError(ctx, "tg.money.onIncoming(function)");
	}
	Track(instance);
	const auto session = ScriptSession(instance);
	auto &data = State();
	const auto id = ++data.next;
	auto watcher = std::make_unique<Watcher>();
	watcher->owner = instance;
	watcher->instance = base::make_weak(instance);
	watcher->kept = KeepFunction(instance, argv[0]);
	const auto weak = watcher->instance;
	const auto kept = watcher->kept;
	watcher->lifetime.add(WatchMoneyIncoming(session));
	MoneyIncomingTransfers(
		session
	) | rpl::filter([=](const MoneyIncomingTransfer &) {
		return !MoneyOff(session) && !MoneyLocked();
	}) | rpl::on_next([=](const MoneyIncomingTransfer &transfer) {
		CallKept(weak, kept, [=](JSContext *ctx) {
			auto result = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, result, "id", NewString(ctx, transfer.id));
			JS_SetPropertyStr(
				ctx,
				result,
				"nano",
				JS_NewBigInt64(ctx, transfer.amount));
			JS_SetPropertyStr(ctx, result, "date", JS_NewInt64(ctx, transfer.date));
			JS_SetPropertyStr(
				ctx,
				result,
				"chatId",
				(transfer.peer
					? JS_NewBigInt64(ctx, MarkedId(transfer.peer))
					: JS_NULL));
			JS_SetPropertyStr(
				ctx,
				result,
				"address",
				(transfer.address.isEmpty()
					? JS_NULL
					: NewString(ctx, transfer.address)));
			JS_SetPropertyStr(ctx, result, "from", NewString(ctx, transfer.from));
			JS_SetPropertyStr(
				ctx,
				result,
				"comment",
				(transfer.comment.isEmpty()
					? JS_NULL
					: NewString(ctx, transfer.comment)));
			return result;
		}, u"tg.money.onIncoming"_q);
	}, watcher->lifetime);
	data.watchers.emplace(id, std::move(watcher));
	return JS_NewInt32(ctx, id);
}

void Unwatch(not_null<Instance*> instance, int id) {
	auto &watchers = State().watchers;
	const auto i = watchers.find(id);
	if (i == end(watchers) || i->second->owner != instance.get()) {
		return;
	}
	ForgetKept(i->second->instance, i->second->kept);
	watchers.erase(i);
}

JSValue NativeMoney(
		JSContext *ctx,
		JSValueConst thisValue,
		int argc,
		JSValueConst *argv,
		int magic) {
	switch (magic) {
	case 0: return Balance(ctx);
	case 1: return Watch(ctx, argc, argv);
	case 2: {
		const auto instance = Instance::From(ctx);
		auto id = 0;
		if (instance
			&& argc > 0
			&& JS_IsNumber(argv[0])
			&& !JS_ToInt32(ctx, &id, argv[0])) {
			Unwatch(instance, id);
		}
		return JS_UNDEFINED;
	}
	}
	return JS_UNDEFINED;
}

constexpr auto kTypings = std::string_view(R"TS(
declare module 'tele' {
  export interface Tg {
    readonly money: Money
  }

  export interface MoneyBalance {
    nano: bigint
    grams: string
    address: string
  }

  export interface MoneyTransfer {
    id: string
    nano: bigint
    grams: string
    date: number
    chatId: bigint | null
    address: string | null
    from: string
    comment: string | null
  }

  export interface Money {
    balance(): Promise<MoneyBalance | null>
    onIncoming(callback: (transfer: MoneyTransfer) => unknown): Disposer
  }
}
)TS");

} // namespace

void AddMoneyNatives(JSContext *ctx, JSValueConst natives) {
	AddNatives(ctx, natives, {
		{ "moneyBalance", NativeMoney, 0, 0 },
		{ "moneyWatch", NativeMoney, 1, 1 },
		{ "moneyUnwatch", NativeMoney, 1, 2 },
	});
}

std::string_view MoneyTypings() {
	return kTypings;
}

} // namespace Tele::Scripting
