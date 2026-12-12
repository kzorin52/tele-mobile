(() => {
	const hidden = (name, value) => Object.defineProperty(globalThis, name, { value });
	const CHANNEL_SHIFT = 1000000000000n;
	const PLACEHOLDER = 0xE000;
	const NEW_MESSAGE = { updateNewMessage: true, updateNewChannelMessage: true, updateNewScheduledMessage: true };
	const EDIT_MESSAGE = { updateEditMessage: true, updateEditChannelMessage: true };
	const MEDIA_TYPES = {
		messageMediaPhoto: 'photo',
		messageMediaPoll: 'poll',
		messageMediaContact: 'contact',
		messageMediaGeo: 'location',
		messageMediaGeoLive: 'location',
		messageMediaVenue: 'venue',
		messageMediaStory: 'story',
		messageMediaGiveaway: 'giveaway',
		messageMediaGiveawayResults: 'giveaway',
		messageMediaInvoice: 'invoice',
		messageMediaDice: 'dice',
		messageMediaWebPage: 'webpage',
		messageMediaGame: 'game',
		messageMediaPaidMedia: 'paidMedia',
		messageMediaToDo: 'todo',
		messageMediaVideoStream: 'videoStream',
		messageMediaWidget: 'widget',
	};
	const TYPING = {
		typing: { _: 'sendMessageTypingAction' },
		cancel: { _: 'sendMessageCancelAction' },
		recordVideo: { _: 'sendMessageRecordVideoAction' },
		uploadVideo: { _: 'sendMessageUploadVideoAction', progress: 0 },
		recordVoice: { _: 'sendMessageRecordAudioAction' },
		uploadVoice: { _: 'sendMessageUploadAudioAction', progress: 0 },
		recordRound: { _: 'sendMessageRecordRoundAction' },
		uploadRound: { _: 'sendMessageUploadRoundAction', progress: 0 },
		uploadPhoto: { _: 'sendMessageUploadPhotoAction', progress: 0 },
		uploadDocument: { _: 'sendMessageUploadDocumentAction', progress: 0 },
		chooseSticker: { _: 'sendMessageChooseStickerAction' },
		chooseContact: { _: 'sendMessageChooseContactAction' },
		playGame: { _: 'sendMessageGamePlayAction' },
	};

	const MIME_TYPES = {
		jpg: 'image/jpeg',
		jpeg: 'image/jpeg',
		png: 'image/png',
		gif: 'image/gif',
		webp: 'image/webp',
		mp4: 'video/mp4',
		webm: 'video/webm',
		mp3: 'audio/mpeg',
		ogg: 'audio/ogg',
		m4a: 'audio/mp4',
		pdf: 'application/pdf',
		zip: 'application/zip',
		json: 'application/json',
		txt: 'text/plain',
		html: 'text/html',
		csv: 'text/csv',
	};

	let natives = null;
	let current = null;

	const markedId = (peer, selfId) => {
		switch (peer?._) {
		case 'peerUser':
		case 'inputPeerUser':
		case 'inputUser':
		case 'inputPeerUserFromMessage':
			return peer.userId;
		case 'peerChat':
		case 'inputPeerChat':
			return -peer.chatId;
		case 'peerChannel':
		case 'inputPeerChannel':
		case 'inputChannel':
		case 'inputPeerChannelFromMessage':
			return -CHANNEL_SHIFT - peer.channelId;
		case 'inputPeerSelf':
		case 'inputUserSelf':
			return selfId ?? null;
		}
		return null;
	};

	const infoOf = (object, selfId) => {
		const username = object?.username
			?? object?.usernames?.find((item) => item.active)?.username;
		const named = username ? { username } : {};
		switch (object?._) {
		case 'user':
			return {
				id: object.id,
				kind: object.bot ? 'bot' : 'user',
				name: [object.firstName, object.lastName].filter(Boolean).join(' '),
				...named,
				input: (object.id === selfId)
					? { _: 'inputPeerSelf' }
					: { _: 'inputPeerUser', userId: object.id, accessHash: object.accessHash ?? 0n },
			};
		case 'chat':
		case 'chatForbidden':
			return {
				id: -object.id,
				kind: 'chat',
				name: object.title,
				input: { _: 'inputPeerChat', chatId: object.id },
			};
		case 'channel':
		case 'channelForbidden':
			return {
				id: -CHANNEL_SHIFT - object.id,
				kind: (object.megagroup || object.gigagroup) ? 'supergroup' : 'channel',
				name: object.title,
				...named,
				input: { _: 'inputPeerChannel', channelId: object.id, accessHash: object.accessHash ?? 0n },
			};
		}
		return undefined;
	};

	const textOf = (input) => {
		if (typeof input === 'string') {
			return { text: input, entities: [] };
		} else if (input !== null && typeof input === 'object' && typeof input.text === 'string') {
			return { text: input.text, entities: input.entities ?? [] };
		}
		throw new TypeError('expected a string or { text, entities }');
	};

	const seconds = (date) => ((date instanceof Date) ? Math.floor(date.getTime() / 1000) : date);

	const containerUpdates = (result) => ((result?._ === 'updates' || result?._ === 'updatesCombined')
		? result.updates
		: (result?._ === 'updateShort') ? [result.update] : []);

	const richTextOf = (value) => {
		switch (value?._) {
		case undefined:
			return '';
		case 'textPlain':
			return value.text;
		case 'textConcat':
			return value.texts.map(richTextOf).join('');
		case 'textMath':
			return value.source;
		case 'textCustomEmoji':
			return value.alt;
		}
		return richTextOf(value.text);
	};

	const richBlocksOf = (blocks) => (blocks ?? []).map((block) => {
		switch (block._) {
		case 'pageBlockMath':
			return block.source;
		case 'pageBlockCover':
			return richBlocksOf([block.cover]);
		case 'pageBlockList':
		case 'pageBlockOrderedList':
			return block.items.map((item) => (item.blocks ? richBlocksOf(item.blocks) : richTextOf(item.text))).join('\n');
		case 'pageBlockTable':
			return block.rows.map((row) => row.cells.map((cell) => richTextOf(cell.text)).join('\t')).join('\n');
		case 'pageBlockDetails':
			return [richTextOf(block.title), richBlocksOf(block.blocks)].filter(Boolean).join('\n');
		}
		return block.blocks ? richBlocksOf(block.blocks) : richTextOf(block.text ?? block.caption?.text);
	}).filter(Boolean).join('\n');

	const sameBytes = (a, b) => (a?.length === b?.length) && a.every((value, index) => value === b[index]);

	const plainOf = (text) => ({ text: text?.text ?? '', entities: text?.entities ?? [] });

	const pollOf = (media) => {
		if (media?._ !== 'messageMediaPoll' || media.poll?._ !== 'poll') {
			return null;
		}
		const { poll, results } = media;
		const counts = results?.results ?? null;
		const total = results?.totalVoters ?? null;
		const answers = poll.answers.map((answer, index) => {
			const counted = counts?.find((item) => sameBytes(item.option, answer.option));
			const voters = counted?.voters ?? null;
			return Object.freeze({
				index,
				text: plainOf(answer.text),
				voters,
				percent: (voters === null || total === null) ? null : (total ? Math.round((voters * 100) / total) : 0),
				chosen: counted?.chosen === true,
				correct: counted?.correct === true,
			});
		});
		return Object.freeze({
			id: poll.id,
			question: plainOf(poll.question),
			answers: Object.freeze(answers),
			totalVoters: total,
			chosen: Object.freeze(answers.filter((answer) => answer.chosen).map((answer) => answer.index)),
			closed: poll.closed === true,
			quiz: poll.quiz === true,
			multipleChoice: poll.multipleChoice === true,
			publicVoters: poll.publicVoters === true,
			closeDate: poll.closeDate ?? null,
			raw: media,
		});
	};

	const todoOf = (media, selfId) => {
		if (media?._ !== 'messageMediaToDo' || media.todo?._ !== 'todoList') {
			return null;
		}
		const completions = media.completions ?? [];
		const items = media.todo.list.map((item) => {
			const done = completions.find((completion) => completion.id === item.id);
			return Object.freeze({
				id: item.id,
				text: plainOf(item.title),
				done: Boolean(done),
				doneBy: done ? markedId(done.completedBy, selfId) : null,
				doneAt: done?.date ?? null,
			});
		});
		return Object.freeze({
			title: plainOf(media.todo.title),
			items: Object.freeze(items),
			othersCanAppend: media.todo.othersCanAppend === true,
			othersCanComplete: media.todo.othersCanComplete === true,
			raw: media,
		});
	};

	const inputMediaOf = (media) => {
		if (media?._ === 'messageMediaPhoto' && media.photo?._ === 'photo') {
			const { id, accessHash, fileReference } = media.photo;
			return { _: 'inputMediaPhoto', id: { _: 'inputPhoto', id, accessHash, fileReference } };
		} else if (media?._ === 'messageMediaDocument' && media.document?._ === 'document') {
			const { id, accessHash, fileReference } = media.document;
			return { _: 'inputMediaDocument', id: { _: 'inputDocument', id, accessHash, fileReference } };
		}
		return null;
	};

	const closedPollOf = ({ creator, ...poll }) => ({
		...poll,
		closed: true,
		hash: 0n,
		answers: poll.answers.map((answer) => {
			const media = inputMediaOf(answer.media);
			return { _: 'inputPollAnswer', text: answer.text, ...(media ? { media } : {}) };
		}),
	});

	class Message {
		#tg;
		#peers;

		constructor(raw, tg = current, peers = undefined) {
			if (raw === null || typeof raw !== 'object' || !['message', 'messageService', 'messageEmpty'].includes(raw._)) {
				throw new TypeError('new Message() needs a TL message object');
			}
			Object.defineProperty(this, 'raw', { value: raw, enumerable: true });
			this.#tg = tg ?? null;
			this.#peers = peers;
		}

		get id() { return this.raw.id; }
		get isService() { return this.raw._ === 'messageService'; }
		get date() { return this.raw.date ?? 0; }
		get editDate() { return this.raw.editDate ?? null; }
		get out() { return this.raw.out === true; }
		get silent() { return this.raw.silent === true; }
		get mentioned() { return this.raw.mentioned === true; }
		get post() { return this.raw.post === true; }
		get isPinned() { return this.raw.pinned === true; }
		get text() {
			if (this.raw._ !== 'message') {
				return '';
			}
			return (this.raw.message || !this.raw.richMessage) ? this.raw.message : richBlocksOf(this.raw.richMessage.blocks);
		}
		get richMessage() { return this.raw.richMessage ?? null; }
		get entities() { return (this.raw._ === 'message') ? (this.raw.entities ?? []) : []; }
		get textWithEntities() { return { text: this.text, entities: this.entities }; }
		get media() { return this.raw.media ?? null; }
		get groupedId() { return this.raw.groupedId ?? null; }
		get forwardedFrom() { return this.raw.fwdFrom ?? null; }
		get viaBotId() { return this.raw.viaBotId ?? null; }
		get views() { return this.raw.views ?? null; }
		get forwards() { return this.raw.forwards ?? null; }
		get reactions() { return this.raw.reactions ?? null; }
		get action() { return this.raw.action ?? null; }

		get mediaType() {
			const media = this.raw.media;
			if (!media || media._ === 'messageMediaEmpty' || media._ === 'messageMediaUnsupported') {
				return null;
			} else if (media._ !== 'messageMediaDocument') {
				return MEDIA_TYPES[media._] ?? 'other';
			}
			let type = 'document';
			for (const attribute of media.document?.attributes ?? []) {
				switch (attribute._) {
				case 'documentAttributeSticker':
					return 'sticker';
				case 'documentAttributeAnimated':
					type = 'gif';
					break;
				case 'documentAttributeVideo':
					if (type !== 'gif') {
						type = attribute.roundMessage ? 'roundVideo' : 'video';
					}
					break;
				case 'documentAttributeAudio':
					type = attribute.voice ? 'voice' : 'music';
					break;
				}
			}
			return type;
		}

		get document() {
			const media = this.raw.media;
			return (media?._ === 'messageMediaDocument' && media.document?._ === 'document') ? media.document : null;
		}

		get photo() {
			const media = this.raw.media;
			return (media?._ === 'messageMediaPhoto' && media.photo?._ === 'photo') ? media.photo : null;
		}

		get duration() {
			for (const attribute of this.document?.attributes ?? []) {
				if (attribute._ === 'documentAttributeVideo' || attribute._ === 'documentAttributeAudio') {
					return attribute.duration;
				}
			}
			return null;
		}

		get replyToMessageId() {
			const reply = this.raw.replyTo;
			return (reply?._ === 'messageReplyHeader') ? (reply.replyToMsgId ?? null) : null;
		}

		get topicId() {
			const reply = this.raw.replyTo;
			return (reply?._ === 'messageReplyHeader' && reply.forumTopic)
				? (reply.replyToTopId ?? reply.replyToMsgId ?? null)
				: null;
		}

		get chatId() {
			return markedId(this.raw.peerId, this.#tg?.selfId);
		}

		get senderId() {
			if (this.raw.fromId) {
				return markedId(this.raw.fromId, this.#tg?.selfId);
			} else if (this.raw.peerId?._ === 'peerUser' && this.out) {
				return this.#tg?.selfId ?? null;
			}
			return this.chatId;
		}

		get chat() { return this.#lookup(this.chatId); }
		get sender() { return this.#lookup(this.senderId); }

		#lookup(id) {
			if (id === null || id === undefined) {
				return null;
			}
			const cached = natives?.peer(id);
			if (cached) {
				return cached;
			}
			for (const object of [...(this.#peers?.users ?? []), ...(this.#peers?.chats ?? [])]) {
				const info = infoOf(object, this.#tg?.selfId);
				if (info?.id === id) {
					return info;
				}
			}
			return null;
		}

		#account(action) {
			if (!this.#tg) {
				throw new TeleError('unsupported', `message.${action}() needs a message that came from tg`);
			}
			return this.#tg;
		}

		#where() {
			return this.chat?.input ?? this.chatId;
		}

		reply(text, options = {}) {
			return this.#account('reply').sendMessage(this.#where(), text, { ...options, replyTo: this.id });
		}

		edit(text, options) {
			return this.#account('edit').editMessage(this.#where(), this.id, text, options);
		}

		delete(options) {
			return this.#account('delete').deleteMessages(this.#where(), [this.id], options);
		}

		react(reaction, options) {
			const list = (reaction === null || reaction === undefined) ? [] : [reaction];
			return this.#account('react').setReaction(this.#where(), this.id, list, options);
		}

		async forward(to, options) {
			const [message] = await this.#account('forward').forwardMessages(this.#where(), [this.id], to, options);
			return message ?? null;
		}

		read() {
			return this.#account('read').readHistory(this.#where(), { maxId: this.id });
		}

		get poll() { return pollOf(this.raw.media); }
		get todo() { return todoOf(this.raw.media, this.#tg?.selfId); }

		#pollOrThrow(action) {
			const poll = this.poll;
			if (!poll) {
				throw new TypeError(`message.${action}(): this message has no poll`);
			}
			return poll;
		}

		#pollFrom(result, poll) {
			const update = containerUpdates(result)
				.find((item) => item._ === 'updateMessagePoll' && item.pollId === poll.id);
			return update
				? pollOf({ _: 'messageMediaPoll', poll: update.poll ?? poll.raw.poll, results: update.results })
				: null;
		}

		async vote(answers) {
			const tg = this.#account('vote');
			const poll = this.#pollOrThrow('vote');
			const list = [answers].flat();
			if (poll.closed) {
				throw new TypeError('message.vote(): the poll is closed');
			} else if (!list.length) {
				throw new TypeError('message.vote(): pass at least one answer index, or use retractVote()');
			} else if (list.length > 1 && !poll.multipleChoice) {
				throw new TypeError('message.vote(): this poll takes one answer');
			} else if (list.some((index) => !Number.isInteger(index) || index < 0 || index >= poll.answers.length)) {
				throw new RangeError(`message.vote(): answer indexes go from 0 to ${poll.answers.length - 1}`);
			}
			const options = [...new Set(list)].map((index) => poll.raw.poll.answers[index].option);
			const result = await tg.call({ _: 'messages.sendVote', peer: await tg.resolvePeer(this.#where()), msgId: this.id, options });
			return this.#pollFrom(result, poll);
		}

		async retractVote() {
			const tg = this.#account('retractVote');
			const poll = this.#pollOrThrow('retractVote');
			const result = await tg.call({ _: 'messages.sendVote', peer: await tg.resolvePeer(this.#where()), msgId: this.id, options: [] });
			return this.#pollFrom(result, poll);
		}

		async refreshPoll() {
			const tg = this.#account('refreshPoll');
			const poll = this.#pollOrThrow('refreshPoll');
			const result = await tg.call({
				_: 'messages.getPollResults',
				peer: await tg.resolvePeer(this.#where()),
				msgId: this.id,
				pollHash: poll.raw.poll.hash ?? 0n,
			});
			return this.#pollFrom(result, poll) ?? poll;
		}

		async closePoll() {
			const tg = this.#account('closePoll');
			const poll = this.#pollOrThrow('closePoll');
			if (poll.closed) {
				return this;
			}
			const { results } = poll.raw;
			const attached = inputMediaOf(poll.raw.attachedMedia);
			const solution = inputMediaOf(results?.solutionMedia);
			const media = {
				_: 'inputMediaPoll',
				poll: closedPollOf(poll.raw.poll),
				...(poll.quiz ? { correctAnswers: poll.answers.filter((answer) => answer.correct).map((answer) => answer.index) } : {}),
				...(attached ? { attachedMedia: attached } : {}),
				...(results?.solution ? { solution: results.solution, solutionEntities: results.solutionEntities ?? [] } : {}),
				...(solution ? { solutionMedia: solution } : {}),
			};
			return tg.editMessage(this.#where(), this.id, null, { media });
		}

		async toggleTodo(done = [], undone = []) {
			const tg = this.#account('toggleTodo');
			const todo = this.todo;
			if (!todo) {
				throw new TypeError('message.toggleTodo(): this message has no checklist');
			}
			const completed = [done].flat();
			const incompleted = [undone].flat();
			const known = new Set(todo.items.map((item) => item.id));
			const unknown = [...completed, ...incompleted].find((id) => !known.has(id));
			if (unknown !== undefined) {
				throw new RangeError(`message.toggleTodo(): ${unknown} isn't an item id of this checklist`);
			} else if (!completed.length && !incompleted.length) {
				return todo;
			}
			const result = await tg.call({
				_: 'messages.toggleTodoCompleted',
				peer: await tg.resolvePeer(this.#where()),
				msgId: this.id,
				completed,
				incompleted,
			});
			const edited = containerUpdates(result)
				.find((item) => EDIT_MESSAGE[item._] === true && item.message.id === this.id);
			return edited ? todoOf(edited.message.media, tg.selfId) : null;
		}

		toJSON() {
			return this.raw;
		}
	}
	hidden('__teleMessage', Message);

	const formatter = (kind, tag) => (first, ...values) => {
		if (typeof first === 'string') {
			return __teleParse(kind, first);
		} else if (!Array.isArray(first) || !Array.isArray(first.raw)) {
			throw new TypeError(`${tag} takes a string or works as a template tag`);
		} else if (values.length > 6400) {
			throw new RangeError(`${tag} takes at most 6400 values`);
		}
		let source = '';
		first.forEach((part, index) => {
			source += part;
			if (index < values.length) {
				source += String.fromCharCode(PLACEHOLDER + index);
			}
		});
		const parsed = __teleParse(kind, source);
		const positions = new Array(parsed.text.length + 1);
		const entities = [];
		let text = '';
		for (let i = 0; i !== parsed.text.length; ++i) {
			positions[i] = text.length;
			const index = parsed.text.charCodeAt(i) - PLACEHOLDER;
			if (index < 0 || index >= values.length) {
				text += parsed.text[i];
				continue;
			}
			const value = values[index];
			const inserted = (value !== null && typeof value === 'object' && typeof value.text === 'string')
				? value
				: { text: (value === null || value === undefined) ? '' : String(value) };
			for (const entity of inserted.entities ?? []) {
				entities.push({ ...entity, offset: entity.offset + text.length });
			}
			text += inserted.text;
		}
		positions[parsed.text.length] = text.length;
		for (const entity of parsed.entities) {
			const start = positions[entity.offset];
			const end = positions[entity.offset + entity.length];
			if (end > start) {
				entities.push({ ...entity, offset: start, length: end - start });
			}
		}
		entities.sort((a, b) => (a.offset - b.offset) || (b.length - a.length));
		return { text, entities };
	};
	hidden('__teleMd', formatter('markdown', 'md'));
	hidden('__teleHtml', formatter('html', 'html'));

	hidden('__teleExpandShortSent', (request, result, selfId) => {
		const peer = request.peer;
		const peerId = (peer._ === 'inputPeerSelf')
			? { _: 'peerUser', userId: selfId }
			: (peer._ === 'inputPeerUser')
			? { _: 'peerUser', userId: peer.userId }
			: (peer._ === 'inputPeerChat')
			? { _: 'peerChat', chatId: peer.chatId }
			: null;
		if (!peerId) {
			return null;
		}
		const entities = result.entities ?? request.entities;
		const message = {
			_: 'message',
			out: true,
			silent: request.silent === true,
			id: result.id,
			fromId: { _: 'peerUser', userId: selfId },
			peerId,
			date: result.date,
			message: request.message,
			...(result.media ? { media: result.media } : {}),
			...(entities ? { entities } : {}),
			...((result.ttlPeriod !== undefined) ? { ttlPeriod: result.ttlPeriod } : {}),
			...((request.replyTo?._ === 'inputReplyToMessage')
				? { replyTo: { _: 'messageReplyHeader', replyToMsgId: request.replyTo.replyToMsgId } }
				: {}),
		};
		return {
			_: 'updates',
			updates: [
				{ _: 'updateMessageID', id: result.id, randomId: request.randomId },
				{ _: 'updateNewMessage', message, pts: result.pts, ptsCount: result.ptsCount },
			],
			users: [],
			chats: [],
			date: result.date,
			seq: 0,
		};
	});

	hidden('__teleRunCommand', async (fn, args, context) => {
		const result = await fn(args, context);
		if (result === undefined || result === null) {
			return null;
		} else if (typeof result === 'string') {
			return { text: result, entities: [] };
		} else if (typeof result === 'object' && typeof result.text === 'string') {
			return { text: result.text, entities: result.entities ?? [] };
		}
		throw new TypeError('a command returns nothing, a string or { text, entities }');
	});

	hidden('__teleRunDecorator', async (fn, raw) => fn(new Message(raw, current)));

	hidden('__teleRunLinks', async (url, handlers, fault) => {
		let link = url;
		for (const handler of handlers) {
			let verdict;
			try {
				verdict = await handler({ url: link });
			} catch (error) {
				fault('interceptLink', error);
				return { verdict: 'open', url };
			}
			if (verdict === 'drop') {
				return { verdict: 'drop' };
			} else if (typeof verdict === 'string' && verdict !== 'open') {
				link = verdict;
			} else if (verdict !== 'open' && verdict !== undefined && verdict !== null) {
				fault('interceptLink', new TypeError("an interceptor returns 'open', 'drop', a new url or nothing"));
				return { verdict: 'open', url };
			}
		}
		return { verdict: 'open', url: link };
	});

	hidden('__teleRunProfileRow', async (peer, handlers, fault) => {
		try {
			const value = await handlers[0](peer);
			return (value === null || value === undefined || value === '')
				? { verdict: 'drop' }
				: { verdict: 'show', url: String(value) };
		} catch (error) {
			fault('profile row', error);
			return { verdict: 'drop' };
		}
	});

	hidden('__teleRunNotifications', async (info, handlers, fault) => {
		const notification = Object.freeze({
			chatId: info.chatId,
			kind: info.kind,
			fromId: info.fromId,
			message: info.message ? new Message(info.message, current) : null,
		});
		for (const handler of handlers) {
			let verdict;
			try {
				verdict = await handler(notification);
			} catch (error) {
				fault('interceptNotification', error);
				return { verdict: 'show' };
			}
			if (verdict === 'drop') {
				return { verdict: 'drop' };
			} else if (verdict !== 'show' && verdict !== undefined && verdict !== null) {
				fault('interceptNotification', new TypeError("an interceptor returns 'show', 'drop' or nothing"));
				return { verdict: 'show' };
			}
		}
		return { verdict: 'show' };
	});

	hidden('__teleRunDrops', async (drop, handlers, fault) => {
		const info = Object.freeze({ ...drop, files: Object.freeze(drop.files.map(Object.freeze)), urls: Object.freeze([...drop.urls]) });
		for (const handler of handlers) {
			let verdict;
			try {
				verdict = await handler(info);
			} catch (error) {
				fault('interceptDrop', error);
				return { verdict: 'accept' };
			}
			if (verdict === 'drop') {
				return { verdict: 'drop' };
			} else if (verdict !== 'accept' && verdict !== undefined && verdict !== null) {
				fault('interceptDrop', new TypeError("an interceptor returns 'accept', 'drop' or nothing"));
				return { verdict: 'accept' };
			}
		}
		return { verdict: 'accept' };
	});

	hidden('__teleRunSends', async (message, handlers, fault) => {
		for (const handler of handlers) {
			let verdict;
			try {
				verdict = await handler({ message });
			} catch (error) {
				fault('interceptSendMessage', error);
				return { verdict: 'fail', message };
			}
			if (verdict === 'drop') {
				return { verdict: 'drop', message };
			} else if (verdict === 'local' && message.kind !== 'text') {
				fault('interceptSendMessage', new TypeError(`'local' works only for text sends, not ${message.kind}`));
				return { verdict: 'fail', message };
			} else if (verdict === 'local') {
				try {
					await current.addLocalMessage(message.chat ?? message.chatId, {
						text: message.text,
						...((message.replyTo !== null) ? { replyTo: message.replyTo } : {}),
					});
				} catch (error) {
					fault('interceptSendMessage', error);
					return { verdict: 'fail', message };
				}
				return { verdict: 'drop', message };
			} else if (verdict !== 'send') {
				fault('interceptSendMessage', new TypeError("an interceptor must return 'send', 'drop' or 'local'"));
				return { verdict: 'fail', message };
			}
		}
		return { verdict: 'send', message };
	});

	const SEND_KINDS = { user: 'user', bot: 'user', chat: 'group', supergroup: 'group', channel: 'channel' };

	const sendMatches = (filter, message) => {
		const text = (typeof message.text === 'string') ? message.text : message.text.text;
		if (filter.text instanceof RegExp) {
			filter.text.lastIndex = 0;
			if (!filter.text.test(text)) {
				return false;
			}
		} else if (typeof filter.text === 'boolean' && filter.text !== (text.length > 0)) {
			return false;
		}
		if (filter.peer !== undefined) {
			const kind = SEND_KINDS[message.chat?.kind] ?? null;
			const wanted = [filter.peer].flat();
			if (!wanted.some((item) => ((typeof item === 'string') ? item === kind : BigInt(item) === message.chatId))) {
				return false;
			}
		}
		return true;
	};

	hidden('__teleExtendTg', (tg, given) => {
		natives = given;
		current = tg;
		const selfId = tg.selfId;
		const rawCall = tg.call;
		tg.call = function call(request, options = undefined) {
			return __teleAbortable(options?.signal, 'tg.call', (id) => rawCall(request, options, id), given.abort);
		};

		const resolvePeer = async (peer) => {
			if (peer instanceof Message) {
				return resolvePeer(peer.chat?.input ?? peer.chatId);
			} else if (peer === 'me' || peer === 'self') {
				return { _: 'inputPeerSelf' };
			} else if (typeof peer === 'string') {
				const trimmed = peer.trim();
				if (/^-?\d+$/.test(trimmed)) {
					return resolvePeer(BigInt(trimmed));
				}
				const name = trimmed.replace(/^(?:https?:\/\/)?t\.me\//, '').replace(/^@/, '');
				const info = await tg.peers.resolve(name);
				if (!info) {
					throw new TeleError('not-found', `nobody has the username @${name}`);
				}
				return info.input;
			} else if (typeof peer === 'number' || typeof peer === 'bigint') {
				const id = BigInt(peer);
				if (id === selfId) {
					return { _: 'inputPeerSelf' };
				}
				const info = given.peerInput(id);
				if (!info) {
					throw new TeleError('not-found', `${id} isn't in tele's cache, pass an input peer or a username`);
				}
				return info.input;
			} else if (peer !== null && typeof peer === 'object') {
				if (peer.input?._) {
					return peer.input;
				}
				switch (peer._) {
				case 'inputPeerSelf':
				case 'inputPeerUser':
				case 'inputPeerChat':
				case 'inputPeerChannel':
				case 'inputPeerUserFromMessage':
				case 'inputPeerChannelFromMessage':
					return peer;
				case 'inputUserSelf':
					return { _: 'inputPeerSelf' };
				case 'inputUser':
					return { _: 'inputPeerUser', userId: peer.userId, accessHash: peer.accessHash };
				case 'inputChannel':
					return { _: 'inputPeerChannel', channelId: peer.channelId, accessHash: peer.accessHash };
				case 'peerUser':
				case 'peerChat':
				case 'peerChannel':
					return resolvePeer(markedId(peer, selfId));
				}
				const info = infoOf(peer, selfId);
				if (info) {
					return info.input;
				}
			}
			throw new TypeError("expected a peer: a marked id, a username, 'me', a TL peer, input peer, user or chat, a PeerInfo or a Message");
		};

		const resolveUser = async (peer) => {
			const input = await resolvePeer(peer);
			switch (input._) {
			case 'inputPeerSelf':
				return { _: 'inputUserSelf' };
			case 'inputPeerUser':
				return { _: 'inputUser', userId: input.userId, accessHash: input.accessHash };
			case 'inputPeerUserFromMessage':
				return { _: 'inputUserFromMessage', peer: input.peer, msgId: input.msgId, userId: input.userId };
			}
			throw new TypeError('expected a user');
		};

		const channelOf = (input) => {
			switch (input._) {
			case 'inputPeerChannel':
				return { _: 'inputChannel', channelId: input.channelId, accessHash: input.accessHash };
			case 'inputPeerChannelFromMessage':
				return { _: 'inputChannelFromMessage', peer: input.peer, msgId: input.msgId, channelId: input.channelId };
			}
			return null;
		};

		const resolveChannel = async (peer) => {
			const channel = channelOf(await resolvePeer(peer));
			if (!channel) {
				throw new TypeError('expected a channel or a supergroup');
			}
			return channel;
		};

		const peerOfInput = (input) => {
			switch (input._) {
			case 'inputPeerSelf':
				return { _: 'peerUser', userId: selfId };
			case 'inputPeerUser':
			case 'inputPeerUserFromMessage':
				return { _: 'peerUser', userId: input.userId };
			case 'inputPeerChat':
				return { _: 'peerChat', chatId: input.chatId };
			}
			return { _: 'peerChannel', channelId: input.channelId };
		};

		const containerOf = (result) => ({
			updates: (result._ === 'updates' || result._ === 'updatesCombined')
				? result.updates
				: (result._ === 'updateShort') ? [result.update] : [],
			peers: { users: result.users ?? [], chats: result.chats ?? [] },
		});

		const sent = (result, randomIds, input, request) => {
			if (result._ === 'updateShortSentMessage') {
				return [new Message({
					_: 'message',
					out: true,
					id: result.id,
					date: result.date,
					peerId: peerOfInput(input),
					fromId: { _: 'peerUser', userId: selfId },
					message: request.message ?? '',
					entities: result.entities ?? request.entities ?? [],
					...(result.media ? { media: result.media } : {}),
				}, tg)];
			}
			const { updates, peers } = containerOf(result);
			const ids = new Map();
			const messages = new Map();
			for (const update of updates) {
				if (update._ === 'updateMessageID') {
					ids.set(update.randomId, update.id);
				} else if (NEW_MESSAGE[update._] === true && update.message._ !== 'messageEmpty') {
					messages.set(update.message.id, update.message);
				}
			}
			return randomIds.map((randomId) => {
				const raw = messages.get(ids.get(randomId));
				return raw ? new Message(raw, tg, peers) : null;
			});
		};

		const replyOf = (options) => {
			const target = options.replyTo ?? options.topicId;
			if (target === undefined) {
				return {};
			}
			return {
				replyTo: {
					_: 'inputReplyToMessage',
					replyToMsgId: target,
					...((options.topicId !== undefined) ? { topMsgId: options.topicId } : {}),
				},
			};
		};

		const commonOf = async (options) => ({
			...(options.silent ? { silent: true } : {}),
			...(options.clearDraft ? { clearDraft: true } : {}),
			...(options.invertMedia ? { invertMedia: true } : {}),
			...((options.scheduleDate !== undefined) ? { scheduleDate: seconds(options.scheduleDate) } : {}),
			...((options.sendAs !== undefined) ? { sendAs: await resolvePeer(options.sendAs) } : {}),
			...replyOf(options),
		});

		const first = (list, what) => {
			const message = list.find(Boolean);
			if (!message) {
				throw new TeleError('internal', `the answer to ${what} had no message in it`);
			}
			return message;
		};

		const localFieldsOf = async (options) => {
			const fields = {};
			if (options.text !== undefined) {
				const content = textOf(options.text);
				fields.message = content.text;
				fields.entities = content.entities;
			}
			if (options.date !== undefined) {
				fields.date = seconds(options.date);
			}
			if (options.from !== undefined) {
				const from = peerOfInput(await resolvePeer(options.from));
				fields.fromId = from;
				fields.out = (from._ === 'peerUser' && from.userId === selfId);
			}
			if (options.out !== undefined) {
				fields.out = options.out;
			}
			if (options.replyTo !== undefined) {
				fields.replyTo = (options.replyTo === null)
					? undefined
					: { _: 'messageReplyHeader', replyToMsgId: options.replyTo };
			}
			if (options.media !== undefined) {
				fields.media = (options.media instanceof Message) ? options.media.media : options.media;
			}
			if (options.action !== undefined) {
				fields.action = options.action;
			}
			return { ...fields, ...(options.raw ?? {}) };
		};

		const localMessageOf = (fields) => {
			const result = { ...fields };
			const service = (result.action !== undefined && result.action !== null);
			result._ = service ? 'messageService' : 'message';
			if (service) {
				delete result.message;
				delete result.entities;
				delete result.media;
			} else {
				delete result.action;
				result.message ??= '';
			}
			for (const key of Object.keys(result)) {
				if (result[key] === undefined || result[key] === null) {
					delete result[key];
				}
			}
			return result;
		};

		class LocalMessage {
			#entry;

			constructor(entry) {
				this.#entry = entry;
			}

			get key() {
				return this.#entry.key;
			}

			get persisted() {
				return this.#entry.persist;
			}

			get opacity() {
				return this.#entry.opacity;
			}

			get raw() {
				return this.#entry.message;
			}

			get chatId() {
				return markedId(this.#entry.message.peerId, selfId);
			}

			get message() {
				return new Message(this.#entry.message, tg);
			}

			async edit(changes = {}) {
				const message = localMessageOf({ ...this.#entry.message, ...(await localFieldsOf(changes)) });
				const opacity = changes.opacity ?? this.#entry.opacity;
				given.localReplace(this.#entry.key, message, opacity);
				this.#entry = { ...this.#entry, message, opacity };
				return this;
			}

			remove() {
				return given.localRemove(this.#entry.key);
			}

			toJSON() {
				return { key: this.key, chatId: this.chatId, persisted: this.persisted, opacity: this.opacity, message: this.raw };
			}
		}

		const wrapMessages = (result) => {
			if (result._ === 'messages.messagesNotModified') {
				return [];
			}
			const peers = { users: result.users, chats: result.chats };
			return result.messages
				.filter((raw) => raw._ !== 'messageEmpty')
				.map((raw) => new Message(raw, tg, peers));
		};

		const historyPage = (input, options) => tg.call({
			_: 'messages.getHistory',
			peer: input,
			offsetId: options.offsetId ?? 0,
			offsetDate: seconds(options.offsetDate ?? 0),
			addOffset: options.addOffset ?? 0,
			limit: options.limit ?? 100,
			maxId: options.maxId ?? 0,
			minId: options.minId ?? 0,
			hash: 0n,
		}).then(wrapMessages);

		async function* iterHistory(peer, options = {}) {
			const input = await resolvePeer(peer);
			const limit = options.limit ?? Infinity;
			const batch = Math.min(options.batchSize ?? 100, 100);
			let offsetId = options.offsetId ?? 0;
			let yielded = 0;
			while (yielded < limit) {
				const page = await historyPage(input, {
					...options,
					offsetId,
					addOffset: 0,
					limit: Math.min(batch, limit - yielded),
				});
				if (!page.length) {
					return;
				}
				for (const message of page) {
					yield message;
					if (++yielded >= limit) {
						return;
					}
				}
				offsetId = page[page.length - 1].id;
			}
		}

		async function* iterDialogs(options = {}) {
			const limit = options.limit ?? Infinity;
			const batch = Math.min(options.batchSize ?? 100, 100);
			const seen = new Set();
			let offsetDate = 0;
			let offsetId = 0;
			let offsetPeer = { _: 'inputPeerEmpty' };
			let yielded = 0;
			while (yielded < limit) {
				const result = await tg.call({
					_: 'messages.getDialogs',
					offsetDate,
					offsetId,
					offsetPeer,
					limit: batch,
					hash: 0n,
					...((options.folderId !== undefined) ? { folderId: options.folderId } : {}),
					...(options.excludePinned ? { excludePinned: true } : {}),
				});
				if (result._ === 'messages.dialogsNotModified') {
					return;
				}
				const peers = { users: result.users, chats: result.chats };
				const infos = new Map();
				for (const object of [...result.users, ...result.chats]) {
					const info = infoOf(object, selfId);
					if (info) {
						infos.set(info.id, info);
					}
				}
				const messages = new Map();
				for (const raw of result.messages) {
					if (raw._ !== 'messageEmpty') {
						messages.set(`${markedId(raw.peerId, selfId)}:${raw.id}`, raw);
					}
				}
				let last = null;
				for (const dialog of result.dialogs) {
					if (dialog._ !== 'dialog') {
						continue;
					}
					const id = markedId(dialog.peer, selfId);
					const raw = messages.get(`${id}:${dialog.topMessage}`);
					if (raw) {
						last = { raw, info: infos.get(id) };
					}
					if (seen.has(id)) {
						continue;
					}
					seen.add(id);
					yield {
						raw: dialog,
						id,
						peer: infos.get(id) ?? null,
						lastMessage: raw ? new Message(raw, tg, peers) : null,
						unreadCount: dialog.unreadCount,
						pinned: dialog.pinned === true,
					};
					if (++yielded >= limit) {
						return;
					}
				}
				if (result._ === 'messages.dialogs' || !result.dialogs.length || !last?.info) {
					return;
				}
				offsetDate = last.raw.date;
				offsetId = last.raw.id;
				offsetPeer = last.info.input;
			}
		}

		const collect = async (iterator) => {
			const result = [];
			for await (const item of iterator) {
				result.push(item);
			}
			return result;
		};

		const shortMessage = (update) => {
			const common = {
				_: 'message',
				id: update.id,
				out: update.out,
				mentioned: update.mentioned,
				mediaUnread: update.mediaUnread,
				silent: update.silent,
				date: update.date,
				message: update.message,
				...(update.entities ? { entities: update.entities } : {}),
				...(update.fwdFrom ? { fwdFrom: update.fwdFrom } : {}),
				...((update.viaBotId !== undefined) ? { viaBotId: update.viaBotId } : {}),
				...(update.replyTo ? { replyTo: update.replyTo } : {}),
				...((update.ttlPeriod !== undefined) ? { ttlPeriod: update.ttlPeriod } : {}),
			};
			switch (update._) {
			case 'updateShortMessage':
				return {
					...common,
					peerId: { _: 'peerUser', userId: update.userId },
					fromId: { _: 'peerUser', userId: update.out ? selfId : update.userId },
				};
			case 'updateShortChatMessage':
				return {
					...common,
					peerId: { _: 'peerChat', chatId: update.chatId },
					fromId: { _: 'peerUser', userId: update.fromId },
				};
			}
			return update.message;
		};

		const members = {
			Message,
			resolvePeer,
			resolveUser,
			resolveChannel,

			async getMe() {
				const [user] = await tg.call({ _: 'users.getUsers', id: [{ _: 'inputUserSelf' }] });
				return user;
			},

			async getUser(peer) {
				const [user] = await tg.call({ _: 'users.getUsers', id: [await resolveUser(peer)] });
				return (user?._ === 'user') ? user : null;
			},

			async getChat(peer) {
				const input = await resolvePeer(peer);
				const channel = channelOf(input);
				const result = channel
					? await tg.call({ _: 'channels.getChannels', id: [channel] })
					: (input._ === 'inputPeerChat')
					? await tg.call({ _: 'messages.getChats', id: [input.chatId] })
					: null;
				if (!result) {
					throw new TypeError('expected a group or a channel');
				}
				return result.chats[0] ?? null;
			},

			async getFullUser(peer) {
				return tg.call({ _: 'users.getFullUser', id: await resolveUser(peer) });
			},

			async getFullChat(peer) {
				const input = await resolvePeer(peer);
				const channel = channelOf(input);
				if (channel) {
					return tg.call({ _: 'channels.getFullChannel', channel });
				} else if (input._ === 'inputPeerChat') {
					return tg.call({ _: 'messages.getFullChat', chatId: input.chatId });
				}
				throw new TypeError('expected a group or a channel');
			},

			async getMessages(peer, ids) {
				const input = await resolvePeer(peer);
				const single = !Array.isArray(ids);
				const list = single ? [ids] : ids;
				const id = list.map((value) => ({ _: 'inputMessageID', id: value }));
				const channel = channelOf(input);
				const result = channel
					? await tg.call({ _: 'channels.getMessages', channel, id })
					: await tg.call({ _: 'messages.getMessages', id });
				const byId = new Map(wrapMessages(result).map((message) => [message.id, message]));
				const found = list.map((value) => byId.get(value) ?? null);
				return single ? found[0] : found;
			},

			async getHistory(peer, options = {}) {
				return historyPage(await resolvePeer(peer), options);
			},

			iterHistory,
			iterDialogs,

			getDialogs(options = {}) {
				return collect(iterDialogs({ limit: 100, ...options }));
			},

			async sendMessage(peer, text, options = {}) {
				const input = await resolvePeer(peer);
				const content = textOf(text);
				const randomId = tg.randomId();
				const request = {
					_: 'messages.sendMessage',
					peer: input,
					message: content.text,
					randomId,
					...(content.entities.length ? { entities: content.entities } : {}),
					...(options.noWebpage ? { noWebpage: true } : {}),
					...(await commonOf(options)),
				};
				return first(sent(await tg.call(request), [randomId], input, request), 'messages.sendMessage');
			},

			async sendMedia(peer, media, options = {}) {
				const input = await resolvePeer(peer);
				const caption = textOf(options.caption ?? '');
				const randomId = tg.randomId();
				const request = {
					_: 'messages.sendMedia',
					peer: input,
					media,
					message: caption.text,
					randomId,
					...(caption.entities.length ? { entities: caption.entities } : {}),
					...(await commonOf(options)),
				};
				return first(sent(await tg.call(request), [randomId], input, request), 'messages.sendMedia');
			},

			async editMessage(peer, id, text, options = {}) {
				const input = await resolvePeer(peer);
				const content = (text === undefined || text === null) ? null : textOf(text);
				const result = await tg.call({
					_: 'messages.editMessage',
					peer: input,
					id,
					...(content ? { message: content.text, entities: content.entities } : {}),
					...(options.noWebpage ? { noWebpage: true } : {}),
					...(options.invertMedia ? { invertMedia: true } : {}),
					...(options.media ? { media: options.media } : {}),
				});
				const { updates, peers } = containerOf(result);
				const update = updates.find((item) => EDIT_MESSAGE[item._] === true && item.message.id === id);
				if (!update) {
					throw new TeleError('internal', 'the answer to messages.editMessage had no message in it');
				}
				return new Message(update.message, tg, peers);
			},

			async deleteMessages(peer, ids, options = {}) {
				const input = await resolvePeer(peer);
				const list = [ids].flat();
				const channel = channelOf(input);
				if (channel) {
					const affected = await tg.call({ _: 'channels.deleteMessages', channel, id: list });
					natives.deleted(input.channelId, list, affected.pts, affected.ptsCount);
				} else {
					const affected = await tg.call({ _: 'messages.deleteMessages', revoke: options.revoke ?? true, id: list });
					natives.deleted(0n, list, affected.pts, affected.ptsCount);
				}
			},

			async forwardMessages(fromPeer, ids, toPeer, options = {}) {
				const from = await resolvePeer(fromPeer);
				const to = await resolvePeer(toPeer);
				const list = [ids].flat();
				const randomIds = list.map(() => tg.randomId());
				const request = {
					_: 'messages.forwardMessages',
					fromPeer: from,
					id: list,
					randomId: randomIds,
					toPeer: to,
					...(options.silent ? { silent: true } : {}),
					...(options.dropAuthor ? { dropAuthor: true } : {}),
					...(options.dropCaption ? { dropMediaCaptions: true } : {}),
					...((options.scheduleDate !== undefined) ? { scheduleDate: seconds(options.scheduleDate) } : {}),
					...((options.topicId !== undefined) ? { topMsgId: options.topicId } : {}),
					...((options.sendAs !== undefined) ? { sendAs: await resolvePeer(options.sendAs) } : {}),
				};
				return sent(await tg.call(request), randomIds, to, request).filter(Boolean);
			},

			async setReaction(peer, id, reactions, options = {}) {
				const reaction = [reactions ?? []].flat().map((item) => ((typeof item === 'string')
					? { _: 'reactionEmoji', emoticon: item }
					: { _: 'reactionCustomEmoji', documentId: BigInt(item.customEmojiId) }));
				await tg.call({
					_: 'messages.sendReaction',
					peer: await resolvePeer(peer),
					msgId: id,
					reaction,
					...(options.big ? { big: true } : {}),
					...(options.addToRecent ? { addToRecent: true } : {}),
				});
			},

			async readHistory(peer, options = {}) {
				natives.read(await resolvePeer(peer), options.maxId ?? 0);
			},

			async sendTyping(peer, action = 'typing', options = {}) {
				const typing = TYPING[action];
				if (!typing) {
					throw new TypeError(`unknown typing action '${action}', expected one of ${Object.keys(TYPING).join(', ')}`);
				}
				await tg.call({
					_: 'messages.setTyping',
					peer: await resolvePeer(peer),
					action: typing,
					...((options.topicId !== undefined) ? { topMsgId: options.topicId } : {}),
				});
			},

			async setDraft(peer, text, options = {}) {
				const content = textOf(text ?? '');
				await tg.call({
					_: 'messages.saveDraft',
					peer: await resolvePeer(peer),
					message: content.text,
					...(content.entities.length ? { entities: content.entities } : {}),
					...(options.noWebpage ? { noWebpage: true } : {}),
					...replyOf(options),
				});
			},

			downloadMedia(target, options) {
				const saveTo = options?.saveTo ?? null;
				const start = (media, chatId, id) => __teleAbortable(
					options?.signal,
					'tg.downloadMedia',
					(abortId) => given.download(media, chatId, id, saveTo, abortId),
					given.abort);
				if (target instanceof Message) {
					if (!target.media) {
						throw new TypeError('tg.downloadMedia: this message has no media');
					}
					return start(target.media, target.chatId, target.id);
				}
				return start(target, null, 0);
			},

			uploadFile(data, options = {}) {
				const bytes = (typeof data === 'string') ? new TextEncoder().encode(data) : data;
				return __teleAbortable(
					options.signal,
					'tg.uploadFile',
					(abortId) => given.upload(bytes, options.fileName ?? 'file', abortId),
					given.abort);
			},

			async sendFile(peer, data, options = {}) {
				const fileName = options.fileName ?? 'file';
				const file = await tg.uploadFile(data, { fileName, signal: options.signal });
				const extension = fileName.includes('.') ? fileName.split('.').pop().toLowerCase() : '';
				const media = options.asPhoto
					? { _: 'inputMediaUploadedPhoto', file }
					: {
						_: 'inputMediaUploadedDocument',
						file,
						mimeType: options.mimeType ?? MIME_TYPES[extension] ?? 'application/octet-stream',
						attributes: [{ _: 'documentAttributeFilename', fileName }],
						...(options.forceDocument ? { forceFile: true } : {}),
					};
				return tg.sendMedia(peer, media, options);
			},

			interceptSendMessage(first, second) {
				const middleware = (typeof first === 'function') ? first : second;
				const filter = (typeof first === 'function') ? {} : (first ?? {});
				if (typeof middleware !== 'function') {
					throw new TypeError('tg.interceptSendMessage(filter?, function)');
				}
				const kinds = (filter.kinds === 'all')
					? ['text', 'files', 'document', 'photo', 'forward', 'inline', 'rich']
					: [filter.kinds ?? 'text'].flat();
				return given.listenSend((context) => (sendMatches(filter, context.message) ? middleware(context) : 'send'), kinds);
			},

			async addLocalMessage(chat, options = {}) {
				const peerId = peerOfInput(await resolvePeer(chat));
				const channel = (given.peerInput(markedId(peerId, selfId))?.kind === 'channel');
				const fields = await localFieldsOf(options);
				const anonymous = (fields.out === false && fields.fromId === undefined);
				const message = localMessageOf({
					id: 0,
					peerId,
					date: seconds(new Date()),
					out: true,
					...(channel ? { post: true } : anonymous ? {} : { fromId: { _: 'peerUser', userId: selfId } }),
					...fields,
				});
				const opacity = options.opacity ?? 0.5;
				const persist = (options.persist === true);
				const key = given.localAdd(message, opacity, persist);
				return new LocalMessage({ key, persist, opacity, message });
			},

			async overridePeer(peer, override) {
				const input = await resolvePeer(peer);
				given.overridePeer(input, override ?? null);
				return __teleDisposer(() => given.overridePeer(input, null));
			},

			localMessages() {
				return given.localList().map((entry) => new LocalMessage(entry));
			},

			registerCommand(options) {
				return given.command(options);
			},

			registerMessageAction(options) {
				return given.messageAction(options);
			},

			registerChatAction(options) {
				const placements = options?.placements ?? ['chat', 'chatRow'];
				const disposers = [];
				try {
					for (const placement of placements) {
						if (placement === 'chat') {
							disposers.push(given.chatAction(options));
						} else if (placement === 'chatRow') {
							disposers.push(given.chatRowAction(options));
						} else {
							throw new TypeError(`tg.registerChatAction: unknown placement '${placement}', expected 'chat' or 'chatRow'`);
						}
					}
				} catch (error) {
					disposers.forEach((dispose) => dispose());
					throw error;
				}
				return __teleDisposer(() => disposers.forEach((dispose) => dispose()));
			},

			registerProfileAction(options) {
				return given.profileAction(options);
			},

			onNewMessage(callback) {
				return given.listenNew((update, peers) => {
					const raw = shortMessage(update);
					if (raw && raw._ !== 'messageEmpty') {
						return callback(new Message(raw, tg, peers));
					}
				});
			},

			onMessageEdited(callback) {
				return given.listenEdit((update, peers) => {
					if (update.message._ !== 'messageEmpty') {
						const previous = given.cached(update.message.peerId, update.message.id);
						return callback(
							new Message(update.message, tg, peers),
							(previous === undefined) ? null : new Message(previous, tg, peers));
					}
				});
			},

			onMessageDeleted(callback) {
				return given.listenDelete((update) => {
					const chatId = (update._ === 'updateDeleteChannelMessages') ? (-CHANNEL_SHIFT - update.channelId) : null;
					return callback({
						chatId,
						ids: update.messages,
						messages: update.messages.map((id) => {
							const raw = given.cached(chatId, id);
							return (raw === undefined) ? null : new Message(raw, tg);
						}),
					});
				});
			},

			compose: {
				async get(peer) {
					return given.composeGet((peer === undefined || peer === null) ? null : await resolvePeer(peer));
				},
				async set(text, peer) {
					return given.composeSet(text, (peer === undefined || peer === null) ? null : await resolvePeer(peer));
				},
				async insert(text, peer) {
					return given.composeInsert(text, (peer === undefined || peer === null) ? null : await resolvePeer(peer));
				},
				onInput(callback) {
					return given.composeOnInput(callback);
				},
			},

			local: {
				dialogs(options) {
					return given.localDialogs(options);
				},
				unread() {
					return given.localUnread();
				},
				folders() {
					return given.localFolders();
				},
				loaded() {
					return given.localLoaded();
				},
				async draft(peer) {
					return given.localDraft(await resolvePeer(peer));
				},
			},

			app: {
				theme: Object.freeze({
					get: () => given.themeGet(),
					setDark: (dark) => given.themeSetDark(Boolean(dark)),
					color: (name) => given.themeColor(String(name)),
					setColors: (colors) => given.themeSetColors(colors),
					onChange: (callback) => given.themeOnChange(callback),
				}),
				window: Object.freeze({
					setTitle: (title) => given.windowSetTitle((title === null || title === undefined) ? null : String(title)),
					setBadge: (count) => given.windowSetBadge((count === null || count === undefined) ? null : Number(count)),
					flash: () => given.windowFlash(),
				}),
				player: Object.freeze({
					current: () => given.playerCurrent(),
					play: () => given.playerControl('play'),
					pause: () => given.playerControl('pause'),
					toggle: () => given.playerControl('toggle'),
					stop: () => given.playerControl('stop'),
					next: () => given.playerControl('next'),
					previous: () => given.playerControl('previous'),
					onChange: (callback) => given.playerOnChange(callback),
				}),
			},

			calls: {
				current: () => given.callCurrent(),
				answer: () => given.callControl('answer'),
				hangup: () => given.callControl('hangup'),
				setMuted: (muted) => given.callControl(muted ? 'mute' : 'unmute'),
				async start(user, options) {
					return given.callStart(await resolvePeer(user), Boolean(options?.video));
				},
				onChange: (callback) => given.callOnChange(callback),
			},

			accounts: {
				list: () => given.accountsList(),
				switchTo: (id) => given.accountsSwitch(BigInt(id)),
				onChange: (callback) => given.accountsOnChange(callback),
			},

			interceptDrop(callback) {
				return given.interceptDrop(callback);
			},

			registerQuickAction(options) {
				return given.registerQuickAction({ ...options, chats: options?.chats ?? 'all' });
			},

			tele: {
				ignored: Object.freeze({
					list: () => given.teleIgnored(),
					async set(peer, ignored) {
						return given.teleSetIgnored(await resolvePeer(peer), Boolean(ignored));
					},
				}),
				ghost: Object.freeze({
					async get(peer) {
						return given.teleGhost(await resolvePeer(peer));
					},
					async set(peer, mode) {
						return given.teleSetGhost(await resolvePeer(peer), String(mode));
					},
					list: () => given.teleGhostChats(),
				}),
				localNames: Object.freeze({
					list: () => given.teleLocalNames(),
					async set(user, name) {
						return given.teleSetLocalName(await resolvePeer(user), (name === null || name === undefined) ? '' : String(name));
					},
				}),
			},

			unsafe: {
				exec: (program, args, options) => given.exec(String(program), [...(args ?? [])].map(String), options ?? {}),
			},

			connection() {
				return given.connection();
			},
			onConnectionChange(callback) {
				return given.onConnectionChange(callback);
			},
			onWake(callback) {
				return given.onWake(callback);
			},
			schedule(when, callback) {
				const DAILY = /^([01]?\d|2[0-3]):([0-5]\d)$/;
				const every = when?.every;
				const daily = when?.daily;
				const at = (when?.at instanceof Date) ? when.at.getTime() : when?.at;
				const kinds = [every, daily, at].filter((value) => value !== undefined).length;
				if (typeof callback !== 'function'
					|| kinds !== 1
					|| (every !== undefined && !(Number.isFinite(every) && every >= 1000))
					|| (daily !== undefined && !DAILY.test(String(daily)))
					|| (at !== undefined && !Number.isFinite(at))) {
					throw new TypeError("tg.schedule({ every: ms >= 1000 } | { daily: 'HH:MM' } | { at: Date | ms }, function)");
				}
				const nextDaily = (from) => {
					const [, hours, minutes] = DAILY.exec(daily);
					const next = new Date(from);
					next.setHours(Number(hours), Number(minutes), 0, 0);
					if (next.getTime() <= from) {
						next.setDate(next.getDate() + 1);
					}
					return next.getTime();
				};
				let due = (at !== undefined) ? at : (every !== undefined) ? (Date.now() + every) : nextDaily(Date.now());
				let timer = 0;
				let stopped = false;
				const arm = () => {
					if (stopped) {
						return;
					}
					const left = due - Date.now();
					if (left > 0) {
						timer = setTimeout(arm, Math.min(left, 60_000));
						return;
					}
					const firedAt = Date.now();
					due = (every !== undefined) ? (firedAt + every) : (daily !== undefined) ? nextDaily(firedAt) : Infinity;
					if (due !== Infinity) {
						timer = setTimeout(arm, Math.min(due - firedAt, 60_000));
					} else {
						stopped = true;
					}
					callback(new Date(firedAt));
				};
				arm();
				const dispose = () => {
					stopped = true;
					clearTimeout(timer);
				};
				return Object.assign(dispose, { [Symbol.dispose]: dispose });
			},

			scripts: (() => {
				const RESERVED = '\u0000';
				const exposed = new Map();
				const pending = new Map();
				let serving = false;
				let awaiting = false;
				let nextCall = 0;
				const checkEvent = (event) => {
					if (typeof event !== 'string' || event.startsWith(RESERVED)) {
						throw new TypeError('a script event is a string that doesn\'t start with \\u0000');
					}
					return event;
				};
				const serve = () => {
					if (serving) {
						return;
					}
					serving = true;
					given.scriptsOn(RESERVED + 'call', async (request, from) => {
						const reply = (answer) => given.scriptsEmit(RESERVED + 'reply', { id: request.id, ...answer }, from.id);
						const handler = exposed.get(request.name);
						if (!handler) {
							reply({ ok: false, code: 'not-found', error: `${request.name} isn't exposed` });
							return;
						}
						try {
							reply({ ok: true, value: (await handler({ args: request.args, from })) ?? null });
						} catch (error) {
							reply({ ok: false, code: 'internal', error: String(error?.message ?? error) });
						}
					});
				};
				const listen = () => {
					if (awaiting) {
						return;
					}
					awaiting = true;
					given.scriptsOn(RESERVED + 'reply', (answer) => {
						const call = pending.get(answer.id);
						if (!call) {
							return;
						}
						pending.delete(answer.id);
						clearTimeout(call.timer);
						if (answer.ok) {
							call.resolve(answer.value);
						} else {
							call.reject(new TeleError(answer.code, answer.error));
						}
					});
				};
				return Object.freeze({
					list() {
						return given.scriptsList();
					},
					stats() {
						return given.scriptsStats();
					},
					emit(event, data, options) {
						return given.scriptsEmit(checkEvent(event), (data === undefined) ? null : data, options?.to ?? null);
					},
					on(event, callback) {
						return given.scriptsOn(checkEvent(event), callback);
					},
					expose(name, handler) {
						if (typeof name !== 'string' || typeof handler !== 'function') {
							throw new TypeError('tg.scripts.expose(name, handler)');
						}
						serve();
						exposed.set(name, handler);
						const dispose = () => {
							if (exposed.get(name) === handler) {
								exposed.delete(name);
							}
						};
						return Object.assign(dispose, { [Symbol.dispose]: dispose });
					},
					call(target, name, ...args) {
						if (typeof target !== 'string' || typeof name !== 'string') {
							throw new TypeError('tg.scripts.call(scriptId, name, ...args)');
						}
						listen();
						const id = ++nextCall;
						const { promise, resolve, reject } = Promise.withResolvers();
						const delivered = given.scriptsEmit(RESERVED + 'call', { id, name, args }, target);
						if (!delivered) {
							reject(new TeleError('not-found', `${target} isn't running or exposes nothing`));
							return promise;
						}
						const timer = setTimeout(() => {
							pending.delete(id);
							reject(new TeleError('timed-out', `${target} didn't answer ${name} in 30 s`));
						}, 30_000);
						pending.set(id, { resolve, reject, timer });
						return promise;
					},
				});
			})(),

			options: {
				list() {
					return given.optionsList();
				},
				get(id) {
					return given.optionsGet(id);
				},
				set(id, value) {
					return given.optionsSet(id, value);
				},
				onChange(id, callback) {
					if (typeof id === 'function') {
						return given.optionsOnChange(id);
					}
					if (typeof callback !== 'function') {
						throw new TypeError('tg.options.onChange(id?, function)');
					}
					return given.optionsOnChange((change) => {
						if (change.id === id) {
							callback(change);
						}
					});
				},
			},

			registerShortcut(keys, callback) {
				return given.registerShortcut(keys, callback);
			},

			registerButton(options) {
				return given.registerButton({ ...options, chats: [options?.chats ?? 'all'].flat() });
			},

			registerProfileRow(options) {
				return given.registerProfileRow(options);
			},

			interceptLink(pattern, handler) {
				if (handler === undefined) {
					return given.interceptLink(pattern);
				} else if (!(pattern instanceof RegExp) || typeof handler !== 'function') {
					throw new TypeError('tg.interceptLink(pattern?, function)');
				}
				return given.interceptLink((context) => {
					pattern.lastIndex = 0;
					return pattern.test(context.url) ? handler(context) : undefined;
				});
			},

			interceptNotification(handler) {
				return given.interceptNotification(handler);
			},

			decorateMessages(decorator) {
				return given.decorate(decorator);
			},

			async decorateMessage(peer, id, decoration) {
				const input = await resolvePeer(peer);
				given.decorateMessage(input, id, decoration ?? null);
				return __teleDisposer(() => given.decorateMessage(input, id, null));
			},

			async getCachedMessage(peer, id) {
				const raw = given.cached(await resolvePeer(peer), id);
				return (raw === undefined) ? null : new Message(raw, tg);
			},
		};
		for (const [name, value] of Object.entries(members)) {
			Object.defineProperty(tg, name, { value, enumerable: true });
		}

		const element = (type) => (options = {}) => Object.freeze({
			...((typeof options === 'string') ? { text: options } : options),
			type,
		});
		const pages = new WeakMap();
		const pageId = (page) => {
			const id = pages.get(page);
			if (id === undefined) {
				throw new TypeError('expected a page from tg.ui.settingsPage');
			}
			return id;
		};
		const patternOf = (value, field) => {
			if (value === undefined) {
				return {};
			} else if (typeof value === 'string') {
				return { [field]: `^${value.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}$` };
			} else if (value instanceof RegExp) {
				return { [field]: value.source, [`${field}Ci`]: value.flags.includes('i') };
			}
			throw new TypeError(`selector.${field} must be a string or a RegExp`);
		};
		const queryOf = (selector) => {
			if (selector === null || typeof selector !== 'object') {
				throw new TypeError('a widget selector is an object: { type?, name?, role?, within?, hidden? }');
			}
			return {
				...patternOf(selector.type, 'type'),
				...patternOf(selector.name, 'name'),
				role: selector.role ?? '',
				hidden: selector.hidden === true,
			};
		};
		const widgetOf = (id) => {
			const info = () => given.widgetInfo(id);
			const field = (name, fallback) => () => info()?.[name] ?? fallback;
			const widget = {
				id,
				get alive() { return info() !== undefined; },
				get type() { return field('type', '')(); },
				get role() { return field('role', '')(); },
				get name() { return field('name', '')(); },
				get value() { return field('value', '')(); },
				get description() { return field('description', '')(); },
				get visible() { return field('visible', false)(); },
				get rect() { return field('rect', { x: 0, y: 0, width: 0, height: 0 })(); },
				parent() {
					const parent = given.widgetParent(id);
					return parent ? widgetOf(parent) : null;
				},
				children() {
					return given.widgetChildren(id).map(widgetOf);
				},
				find(selector, limit) {
					return findWidgets(id, selector, limit);
				},
				closest(selector) {
					const query = queryOf(selector);
					const type = query.type === undefined ? null : new RegExp(query.type, query.typeCi ? 'i' : '');
					const name = query.name === undefined ? null : new RegExp(query.name, query.nameCi ? 'i' : '');
					for (let current = widget.parent(); current; current = current.parent()) {
						if ((!type || type.test(current.type))
							&& (!name || name.test(current.name))
							&& (!query.role || query.role === current.role)
							&& (selector.within === undefined || current.closest(selector.within))) {
							return current;
						}
					}
					return null;
				},
				setVisible(visible) {
					given.widgetSetVisible(id, visible === true);
				},
				setText(text) {
					return given.widgetSetText(id, String(text));
				},
				insert(where, page) {
					if (where !== 'before' && where !== 'after') {
						throw new TypeError("widget.insert('before' | 'after', page)");
					}
					const result = given.widgetInsert(id, where === 'before', pageId(page));
					if (result === undefined) {
						throw new TeleError('not-found', 'this page was disposed, or this account has no window');
					} else if (!result) {
						throw new TeleError('not-found', "this widget isn't inside a vertical layout tele can insert into");
					}
					return result;
				},
				insertRow(row) {
					if (row === null || typeof row !== 'object') {
						throw new TypeError('widget.insertRow({ label, value, index?, onClick? })');
					}
					const result = given.widgetInsertRow(
						id,
						row.index ?? -1,
						String(row.label ?? ''),
						String(row.value ?? ''),
						(typeof row.onClick === 'function') ? row.onClick : undefined);
					if (!result) {
						throw new TeleError('not-found', "this widget isn't a table");
					}
					return result;
				},
				addMenuItem(item) {
					if (typeof item?.onClick !== 'function') {
						throw new TypeError('widget.addMenuItem({ text, onClick })');
					}
					const result = given.widgetAddMenuItem(id, String(item.text ?? ''), item.onClick, item.icon);
					if (!result) {
						throw new TeleError('not-found', "this widget isn't inside a popup menu");
					}
					return result;
				},
				click() {
					return given.widgetClick(id);
				},
			};
			return Object.freeze(widget);
		};
		const findWidgets = (root, selector, limit) => {
			const query = queryOf(selector);
			const within = selector.within;
			if (within === undefined) {
				return given.widgetsFind(root, query, limit ?? 1000).map(widgetOf);
			}
			const result = [];
			const max = limit ?? 1000;
			for (const scope of findWidgets(root, within, 1000)) {
				for (const found of given.widgetsFind(scope.id, query, max - result.length)) {
					if (!result.some((widget) => widget.id === found)) {
						result.push(widgetOf(found));
					}
				}
				if (result.length >= max) {
					break;
				}
			}
			return result;
		};
		const widgets = Object.freeze({
			roots() {
				return given.widgetRoots().map(widgetOf);
			},
			find(selector, limit) {
				return findWidgets(0, selector, limit);
			},
			observe(selector, callback) {
				if (typeof callback !== 'function') {
					throw new TypeError('tg.ui.widgets.observe(selector, callback)');
				}
				const query = queryOf(selector);
				const name = query.name === undefined ? null : new RegExp(query.name, query.nameCi ? 'i' : '');
				const within = selector.within;
				return given.widgetsObserve(query, (id) => {
					const widget = widgetOf(id);
					if (name && !name.test(widget.name)) {
						return;
					} else if (within && !widget.closest(within)) {
						return;
					}
					return callback(widget);
				});
			},
		});
		Object.assign(tg.ui, {
			widgets,
			header: element('header'),
			button: element('button'),
			check: element('check'),
			select: element('select'),
			slider: element('slider'),
			input: element('input'),
			separator: element('separator'),
			item: element('item'),
			color: element('color'),
			keybind: element('keybind'),
			text: element('text'),
			image: element('image'),
			progress: element('progress'),
			peer: (options) => {
				const peer = options?.peer;
				return Object.freeze({
					...options,
					peer: (peer === 'me') ? tg.selfId : (typeof peer?.id === 'bigint') ? peer.id : peer,
					type: 'peer',
				});
			},
			registerMenuItem(options) {
				return given.registerMenuItem(options);
			},
			registerSettingsEntry(options) {
				return given.registerSettingsEntry({ ...options, page: pageId(options?.page) });
			},
			openSection(page) {
				return given.openSection(pageId(page));
			},
			settingsPage(options) {
				if (typeof options?.items !== 'function') {
					throw new TypeError('tg.ui.settingsPage({ title, items: () => [...] })');
				}
				const id = given.page(options.title ?? '', options.items);
				const page = Object.freeze({
					title: options.title ?? '',
					invalidate: () => given.invalidatePage(id),
					dispose: () => given.disposePage(id),
				});
				pages.set(page, id);
				return page;
			},
			openPage(page) {
				given.openPage(pageId(page));
			},
			async openChat(peer, options = {}) {
				given.openChat(await resolvePeer(peer), options.message ?? 0, options.topic ?? 0);
			},
			async openProfile(peer) {
				given.openProfile(await resolvePeer(peer));
			},
			openSettings(section = 'main') {
				given.openSettings(section);
			},
			back() {
				given.back();
			},
			current() {
				return given.current();
			},
			onChatOpened(callback) {
				return given.onChatOpened(callback);
			},
			openFile(options = {}) {
				return given.openFile(options);
			},
			saveFile(data, options = {}) {
				return given.saveFile(data, options);
			},
		});
		Object.defineProperty(tg, 'registerSettings', {
			enumerable: true,
			value: (page) => {
				const id = pageId(page);
				given.registerSettings(id);
				return __teleDisposer(() => given.unregisterSettings(id));
			},
		});
		for (const extension of globalThis.__teleExtensions ?? []) {
			try {
				extension.tg?.(tg, given, { pageId, resolvePeer });
			} catch (error) {
				console.error(`tele extension ${extension.name ?? '?'}: ${error?.stack ?? error}`);
			}
		}
		for (const name of ['app', 'compose', 'local', 'calls', 'accounts', 'tele', 'unsafe', 'options']) {
			Object.freeze(tg[name]);
		}
	});
	hidden('__teleExtendGlobals', (given) => {
		for (const extension of globalThis.__teleExtensions ?? []) {
			try {
				extension.globals?.(given);
			} catch (error) {
				console.error(`tele extension ${extension.name ?? '?'}: ${error?.stack ?? error}`);
			}
		}
	});
})();
