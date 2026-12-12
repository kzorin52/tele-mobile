/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_messages_search_merged.h"

#include "history/history.h"

namespace Api {

MessagesSearchMerged::MessagesSearchMerged(not_null<History*> history)
: _apiSearch(history) {
	if (const auto migrated = history->migrateFrom()) {
		_migratedSearch.emplace(migrated);
	}
	const auto checkWaitingForTotal = [=] {
		if (_waitingForTotal) {
			if (_concatedFound.total >= 0 && _migratedFirstFound.total >= 0) {
				_waitingForTotal = false;
				_concatedFound.total += _migratedFirstFound.total;
				refreshPartial();
				_newFounds.fire({});
			}
		} else {
			refreshPartial();
			_newFounds.fire({});
		}
	};

	const auto checkFull = [=](const FoundMessages &data) {
		if (data.total == int(_concatedFound.messages.size())) {
			_isFull = true;
			addFound(_migratedFirstFound);
		}
	};

	_apiSearch.messagesFounds(
	) | rpl::on_next([=](const FoundMessages &data) {
		_partial = data.partial;
		if (data.nextToken == _concatedFound.nextToken) {
			addFound(data);
			checkFull(data);
			refreshPartial();
			_nextFounds.fire({});
		} else {
			_concatedFound = data;
			checkFull(data);
			checkWaitingForTotal();
		}
	}, _lifetime);

	if (_migratedSearch) {
		_migratedSearch->messagesFounds(
		) | rpl::on_next([=](const FoundMessages &data) {
			_migratedPartial = data.partial;
			if (_isFull) {
				addFound(data);
			}
			if (data.nextToken == _migratedFirstFound.nextToken) {
				refreshPartial();
				_nextFounds.fire({});
			} else {
				_migratedFirstFound = data;
				checkWaitingForTotal();
			}
		}, _lifetime);
	}
}

void MessagesSearchMerged::disableMigrated() {
	_migratedSearch = std::nullopt;
	_waitingForTotal = false;
	_isFull = false;
}

void MessagesSearchMerged::addFound(const FoundMessages &data) {
	for (const auto &message : data.messages) {
		_concatedFound.messages.push_back(message);
	}
}

void MessagesSearchMerged::refreshPartial() {
	if (!_apiSearch.filtersLocally()) {
		return;
	}
	const auto partial = _partial || (_migratedSearch && _migratedPartial);
	_concatedFound.partial = partial;
	_concatedFound.total = int(_concatedFound.messages.size())
		+ (partial ? 1 : 0);
}

const FoundMessages &MessagesSearchMerged::messages() const {
	return _concatedFound;
}

const MessagesSearch::Request &MessagesSearchMerged::request() const {
	return _request;
}

void MessagesSearchMerged::clear() {
	_concatedFound = {};
	_migratedFirstFound = {};
	_waitingForTotal = false;
	_isFull = false;
	_partial = false;
	_migratedPartial = false;
}

void MessagesSearchMerged::search(const Request &search) {
	_request = search;
	_isFull = false;
	_partial = false;
	_migratedPartial = false;
	_waitingForTotal = (_migratedSearch != std::nullopt);
	if (_migratedSearch) {
		_migratedSearch->searchMessages(search);
	}
	_apiSearch.searchMessages(search);
}

void MessagesSearchMerged::searchMore() {
	if (_migratedSearch && _isFull) {
		_migratedSearch->searchMore();
	} else {
		_apiSearch.searchMore();
	}
}

void MessagesSearchMerged::resume() {
	_apiSearch.resume();
	if (_migratedSearch) {
		_migratedSearch->resume();
	}
}

rpl::producer<> MessagesSearchMerged::newFounds() const {
	return _newFounds.events();
}

rpl::producer<> MessagesSearchMerged::nextFounds() const {
	return _nextFounds.events();
}

} // namespace Api
