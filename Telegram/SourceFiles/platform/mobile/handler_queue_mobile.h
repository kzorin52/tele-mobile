/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Platform {

template <typename Value>
class HandlerQueue final {
public:
	void setHandler(Fn<void(Value &&)> handler) {
		_handler = std::move(handler);
		flushDelayed();
	}
	void deliver(Value &&value) {
		_pending.push_back(std::move(value));
		flushDelayed();
	}

private:
	void flushDelayed() {
		if (_handler && !_pending.empty()) {
			crl::on_main([=] { flush(); });
		}
	}
	void flush() {
		if (const auto handler = _handler) {
			for (auto &value : base::take(_pending)) {
				handler(std::move(value));
			}
		}
	}

	Fn<void(Value &&)> _handler;
	std::vector<Value> _pending;

};

} // namespace Platform
