/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_messages_search.h"

#include "apiwrap.h"
#include "data/data_channel.h"
#include "data/data_histories.h"
#include "data/data_message_reaction_id.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "tele/tele_search_types.h"

namespace Api {
namespace {

constexpr auto kSearchPerPage = 50;

[[nodiscard]] MessageIdsList HistoryItemsFromTL(
		not_null<Data::Session*> data,
		const QVector<MTPMessage> &messages) {
	auto result = MessageIdsList();
	for (const auto &message : messages) {
		const auto peerId = PeerFromMessage(message);
		if (data->peerLoaded(peerId)) {
			if (DateFromMessage(message)) {
				const auto item = data->addNewMessage(
					message,
					MessageFlags(),
					NewMessageType::Existing);
				result.push_back(item->fullId());
			}
		} else {
			LOG(("API Error: a search results with not loaded peer %1"
				).arg(peerId.value));
		}
	}
	return result;
}

[[nodiscard]] QString RequestToToken(
		const MessagesSearch::Request &request) {
	auto result = request.query;
	if (request.from) {
		result += '\n' + QString::number(request.from->id.value);
	}
	for (const auto &tag : request.tags) {
		result += '\n';
		if (const auto customId = tag.custom()) {
			result += u"custom"_q + QString::number(customId);
		} else {
			result += u"emoji"_q + tag.emoji();
		}
	}
	switch (request.filter) {
	case SearchFilter::NoFilter: break;
	case SearchFilter::Pinned: result += u"\npinned"_q; break;
	default: result += Tele::SearchTypeToken(request.filter); break;
	}
	return result;
}

[[nodiscard]] MTPMessagesFilter PrepareFilter(SearchFilter filter) {
	switch (filter) {
	case SearchFilter::Pinned:
		return MTP_inputMessagesFilterPinned();
	case SearchFilter::NoFilter:
		return MTP_inputMessagesFilterEmpty();
	default: return Tele::SearchTypeFilter(filter);
	}
	return MTP_inputMessagesFilterEmpty();
}

} // namespace

MessagesSearch::MessagesSearch(not_null<History*> history)
: _history(history) {
}

MessagesSearch::~MessagesSearch() {
	_history->owner().histories().cancelRequest(
		base::take(_searchInHistoryRequest));
}

void MessagesSearch::searchMessages(Request request) {
	_history->owner().histories().cancelRequest(
		base::take(_searchInHistoryRequest));
	_request = std::move(request);
	_offsetId = {};
	_combo = nullptr;
	_comboFound.clear();
	_comboCount = 0;
	const auto from = _history->peer->isUser() ? nullptr : _request.from;
	if (Tele::SearchTypeCombines(from, _request.filter)) {
		_combo = std::make_unique<Tele::SearchTypeCombo>(
			not_null<PeerData*>(from),
			_request.filter);
	}
	searchRequest();
	if (_combo) {
		const auto nextToken = RequestToToken(_request);
		_combo->probe({
			.peer = _history->peer,
			.query = _request.query,
			.tags = _request.tags,
			.topMsgId = _request.topMsgId,
		}, [=](const MTPmessages_Messages *result) {
			if (result) {
				searchReceived(*result, _requestId, nextToken);
			} else {
				_requestId = 0;
				_messagesFounds.fire({ 0, MessageIdsList(), nextToken });
			}
		});
	}
}

void MessagesSearch::searchMore() {
	if (_searchInHistoryRequest || _requestId) {
		return;
	} else if (_combo && !_combo->pages().take()) {
		return;
	}
	searchRequest();
}

void MessagesSearch::resume() {
	if (_combo && _combo->pages().resume()) {
		searchMore();
	}
}

bool MessagesSearch::filtersLocally() const {
	return (_combo != nullptr);
}

void MessagesSearch::searchRequest() {
	const auto nextToken = RequestToToken(_request);
	if (!_offsetId && !_combo) {
		const auto it = _cacheOfStartByToken.find(nextToken);
		if (it != end(_cacheOfStartByToken)) {
			_requestId = 0;
			searchReceived(it->second, _requestId, nextToken);
			return;
		}
	}
	auto callback = [=](Fn<void()> finish) {
		using Flag = MTPmessages_Search::Flag;
		const auto from = _request.from;
		const auto fromPeer = (_history->peer->isUser()
			|| (_combo && !_combo->sendsFrom()))
			? nullptr
			: from;
		const auto savedPeer = _history->peer->isSelf() ? from : nullptr;
		_requestId = _history->session().api().request(MTPmessages_Search(
			MTP_flags((fromPeer ? Flag::f_from_id : Flag())
				| (savedPeer ? Flag::f_saved_peer_id : Flag())
				| (_request.topMsgId ? Flag::f_top_msg_id : Flag())
				| (_request.tags.empty() ? Flag() : Flag::f_saved_reaction)),
			_history->peer->input(),
			MTP_string(_request.query),
			(fromPeer ? fromPeer->input() : MTP_inputPeerEmpty()),
			(savedPeer ? savedPeer->input() : MTP_inputPeerEmpty()),
			MTP_vector_from_range(_request.tags | ranges::views::transform(
				Data::ReactionToMTP
			)),
			MTP_int(_request.topMsgId), // top_msg_id
			(_combo ? _combo->filter() : PrepareFilter(_request.filter)),
			MTP_int(0), // min_date
			MTP_int(0), // max_date
			MTP_int(_offsetId), // offset_id
			MTP_int(0), // add_offset
			MTP_int(_combo ? _combo->limit() : kSearchPerPage),
			MTP_int(0), // max_id
			MTP_int(0), // min_id
			MTP_long(0) // hash
		)).done([=](const TLMessages &result, mtpRequestId id) {
			_searchInHistoryRequest = 0;
			searchReceived(result, id, nextToken);
			finish();
		}).fail([=](const MTP::Error &error, mtpRequestId id) {
			_searchInHistoryRequest = 0;

			const auto current = (_requestId == id);
			if (current && _combo && _combo->holdFailed()) {
				finish();
				return;
			} else if (current) {
				_requestId = 0;
			}
			const auto terminal = (error.type() == u"SEARCH_QUERY_EMPTY"_q)
				|| (error.type() == u"INPUT_FILTER_INVALID"_q);
			if (current && _combo) {
				if (terminal) {
					(void)_combo->pages().received(0, true);
				}
				_messagesFounds.fire({
					_comboCount + (terminal ? 0 : 1),
					base::take(_comboFound),
					nextToken,
					!terminal,
				});
			} else if (terminal) {
				_messagesFounds.fire({ 0, MessageIdsList(), nextToken });
			}

			finish();
		}).send();
		return _requestId;
	};
	_searchInHistoryRequest = _history->owner().histories().sendRequest(
		_history,
		Data::Histories::RequestType::History,
		std::move(callback));
}

void MessagesSearch::searchReceived(
		const TLMessages &result,
		mtpRequestId requestId,
		const QString &nextToken) {
	if (requestId != _requestId) {
		return;
	} else if (_combo && _combo->hold(result)) {
		return;
	}
	auto &owner = _history->owner();
	auto complete = false;
	auto found = result.match([&](const MTPDmessages_messages &data) {
		complete = true;
		if (_requestId != 0) {
			// Don't apply cached data!
			owner.processUsers(data.vusers());
			owner.processChats(data.vchats());
			_history->peer->processTopics(data.vtopics());
		}
		auto items = HistoryItemsFromTL(&owner, data.vmessages().v);
		const auto total = int(data.vmessages().v.size());
		return FoundMessages{ total, std::move(items), nextToken };
	}, [&](const MTPDmessages_messagesSlice &data) {
		if (_requestId != 0) {
			// Don't apply cached data!
			owner.processUsers(data.vusers());
			owner.processChats(data.vchats());
			_history->peer->processTopics(data.vtopics());
		}
		auto items = HistoryItemsFromTL(&owner, data.vmessages().v);
		// data.vnext_rate() is used only in global search.
		const auto total = int(data.vcount().v);
		return FoundMessages{ total, std::move(items), nextToken };
	}, [&](const MTPDmessages_channelMessages &data) {
		if (_requestId != 0) {
			// Don't apply cached data!
			owner.processUsers(data.vusers());
			owner.processChats(data.vchats());
			if (const auto channel = _history->peer->asChannel()) {
				channel->ptsReceived(data.vpts().v);
			} else {
				LOG(("API Error: "
					"received messages.channelMessages when no channel "
					"was passed!"));
			}
			_history->peer->processTopics(data.vtopics());
		}
		auto items = HistoryItemsFromTL(&owner, data.vmessages().v);
		const auto total = int(data.vcount().v);
		return FoundMessages{ total, std::move(items), nextToken };
	}, [&](const MTPDmessages_messagesNotModified &data) {
		complete = true;
		return FoundMessages{};
	});
	if (!_offsetId) {
		_cacheOfStartByToken.emplace(nextToken, result);
	}
	_requestId = 0;
	_offsetId = found.messages.empty()
		? MsgId()
		: found.messages.back().msg;
	if (_combo) {
		const auto full = complete || found.messages.empty();
		auto matches = 0;
		for (const auto &id : found.messages) {
			const auto item = owner.message(id);
			if (item && _combo->matches(item)) {
				_comboFound.push_back(id);
				++matches;
			}
		}
		_comboCount += matches;
		if (_combo->pages().received(matches, full)
			&& _combo->pages().take()) {
			searchRequest();
			return;
		}
		found.messages = base::take(_comboFound);
		found.total = _comboCount + (full ? 0 : 1);
		found.partial = !full;
	}
	_messagesFounds.fire(std::move(found));
}

rpl::producer<FoundMessages> MessagesSearch::messagesFounds() const {
	return _messagesFounds.events();
}

} // namespace Api
