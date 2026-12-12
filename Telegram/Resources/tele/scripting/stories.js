(() => {
	const CHANNEL_SHIFT = 1000000000000n;
	const PRIVACY = ['everyone', 'contacts', 'close', 'selected'];

	const markedOf = (peer, selfId) => {
		switch (peer?._) {
		case 'peerUser':
		case 'inputPeerUser':
		case 'inputPeerUserFromMessage':
			return peer.userId;
		case 'peerChat':
		case 'inputPeerChat':
			return -peer.chatId;
		case 'peerChannel':
		case 'inputPeerChannel':
		case 'inputPeerChannelFromMessage':
			return -CHANNEL_SHIFT - peer.channelId;
		case 'inputPeerSelf':
			return selfId;
		}
		return null;
	};

	const reactionOf = (reaction) => {
		switch (reaction?._) {
		case 'reactionEmoji':
			return reaction.emoticon;
		case 'reactionCustomEmoji':
			return { customEmojiId: reaction.documentId };
		}
		return null;
	};

	const inputReactionOf = (reaction) => {
		if (reaction === null || reaction === undefined) {
			return { _: 'reactionEmpty' };
		} else if (typeof reaction === 'string') {
			return { _: 'reactionEmoji', emoticon: reaction };
		} else if (typeof reaction === 'object' && reaction.customEmojiId !== undefined) {
			return { _: 'reactionCustomEmoji', documentId: BigInt(reaction.customEmojiId) };
		}
		throw new TypeError('tg.stories.react: a reaction is an emoji string, { customEmojiId } or null');
	};

	const mediaOf = (media) => {
		switch (media?._) {
		case 'messageMediaPhoto':
			return { type: 'photo', photo: media.photo ?? null, raw: media };
		case 'messageMediaDocument': {
			const video = (media.document?._ === 'document')
				? media.document.attributes.find((attribute) => attribute._ === 'documentAttributeVideo')
				: undefined;
			return { type: 'video', document: media.document ?? null, duration: video?.duration ?? null, raw: media };
		}
		case 'messageMediaVideoStream':
			return { type: 'live', raw: media };
		}
		return { type: 'other', raw: media };
	};

	const privacyOf = (raw) => (raw.closeFriends
		? 'close'
		: raw.selectedContacts
		? 'selected'
		: raw.contacts
		? 'contacts'
		: raw.public
		? 'everyone'
		: 'other');

	const storyOf = (raw, peer, selfId) => ({
		id: raw.id,
		peer,
		from: raw.fromId ? markedOf(raw.fromId, selfId) : null,
		date: raw.date,
		expireDate: raw.expireDate,
		caption: raw.caption ?? '',
		entities: raw.entities ?? [],
		media: mediaOf(raw.media),
		views: raw.views
			? {
				count: raw.views.viewsCount,
				reactions: raw.views.reactionsCount ?? 0,
				forwards: raw.views.forwardsCount ?? 0,
				recentViewers: raw.views.recentViewers ?? [],
			}
			: null,
		privacy: privacyOf(raw),
		pinned: raw.pinned === true,
		closeFriends: raw.closeFriends === true,
		out: raw.out === true,
		edited: raw.edited === true,
		noForwards: raw.noforwards === true,
		sentReaction: reactionOf(raw.sentReaction),
		raw,
	});

	const textOf = (text, what) => {
		if (typeof text === 'string') {
			return { text, entities: [] };
		} else if (text !== null && typeof text === 'object' && typeof text.text === 'string') {
			return { text: text.text, entities: text.entities ?? [] };
		}
		throw new TypeError(`${what}: caption is a string or { text, entities }`);
	};

	const isStoryId = (id) => Number.isInteger(id) && id > 0 && id <= 0x7fffffff;

	const IMAGE_BRANDS = ['heic', 'heix', 'heim', 'heis', 'mif1', 'msf1', 'avif', 'avis'];

	const isVideo = (bytes) => {
		const tag = (offset) => String.fromCharCode(...bytes.subarray(offset, offset + 4));
		return bytes.length > 12 && tag(4) === 'ftyp' && !IMAGE_BRANDS.includes(tag(8));
	};

	const storyIdsOf = (ids, what) => {
		const list = [ids].flat();
		if (!list.every(isStoryId)) {
			throw new TypeError(`${what}: story ids are positive integers`);
		}
		return list;
	};

	const updatesOf = (result) => ((result._ === 'updates' || result._ === 'updatesCombined')
		? result.updates
		: (result._ === 'updateShort')
		? [result.update]
		: []);

	globalThis.__teleExtensions.push({
		name: 'stories',
		tg(tg, natives, { resolvePeer }) {
			const selfId = tg.selfId;

			const target = async (peer) => {
				const input = await resolvePeer(peer);
				return { input, id: markedOf(input, selfId) };
			};

			const storiesOf = async (input, peer, items) => {
				const full = new Map();
				const skipped = [];
				for (const item of items) {
					if (item._ === 'storyItem') {
						full.set(item.id, item);
					} else if (item._ === 'storyItemSkipped') {
						skipped.push(item.id);
					}
				}
				if (skipped.length) {
					const result = await tg.call({ _: 'stories.getStoriesByID', peer: input, id: skipped });
					for (const raw of result.stories) {
						if (raw._ === 'storyItem') {
							full.set(raw.id, raw);
						}
					}
				}
				return items
					.map((item) => full.get(item.id))
					.filter(Boolean)
					.map((raw) => storyOf(raw, peer, selfId));
			};

			const get = async (peer, ids) => {
				const single = !Array.isArray(ids);
				const list = storyIdsOf(ids, 'tg.stories.get');
				const { input, id } = await target(peer);
				const result = list.length
					? await tg.call({ _: 'stories.getStoriesByID', peer: input, id: list })
					: { stories: [] };
				const found = new Map();
				for (const raw of result.stories) {
					if (raw._ === 'storyItem') {
						found.set(raw.id, storyOf(raw, id, selfId));
					}
				}
				const stories = list.map((item) => found.get(item) ?? null);
				return single ? stories[0] : stories;
			};

			const page = async (method, what, peer, options = {}) => {
				const limit = options.limit ?? 100;
				const offsetId = options.offsetId ?? 0;
				if (!Number.isInteger(limit) || limit < 1 || limit > 100) {
					throw new TypeError(`${what}: limit is 1 to 100`);
				} else if (!Number.isInteger(offsetId) || offsetId < 0) {
					throw new TypeError(`${what}: offsetId is a story id or 0`);
				}
				const { input, id } = await target(peer);
				const result = await tg.call({ _: method, peer: input, offsetId, limit });
				return storiesOf(input, id, result.stories);
			};

			const rulesOf = async (privacy, users, what) => {
				if (!PRIVACY.includes(privacy)) {
					throw new TypeError(`${what}: unknown privacy '${privacy}', expected ${PRIVACY.join(', ')}`);
				}
				const list = await Promise.all([users ?? []].flat().map((user) => tg.resolveUser(user)));
				const except = list.length ? [{ _: 'inputPrivacyValueDisallowUsers', users: list }] : [];
				switch (privacy) {
				case 'everyone':
					return [{ _: 'inputPrivacyValueAllowAll' }, ...except];
				case 'contacts':
					return [{ _: 'inputPrivacyValueAllowContacts' }, ...except];
				case 'close':
					return [{ _: 'inputPrivacyValueAllowCloseFriends' }];
				}
				if (!list.length) {
					throw new TypeError(`${what}: privacy 'selected' needs users`);
				}
				return [{ _: 'inputPrivacyValueAllowUsers', users: list }];
			};

			const storyFrom = async (result, input, peer, storyId, what) => {
				const raw = updatesOf(result).find((update) => update._ === 'updateStory'
					&& update.story._ === 'storyItem'
					&& (storyId === undefined || update.story.id === storyId))?.story;
				if (raw) {
					return storyOf(raw, peer, selfId);
				} else if (storyId !== undefined) {
					const story = await get(input, storyId);
					if (story) {
						return story;
					}
				}
				throw new TeleError('internal', `the answer to ${what} had no story in it`);
			};

			const uploadedMedia = async (bytes, fileName) => {
				if (!isVideo(bytes)) {
					return { _: 'inputMediaUploadedPhoto', file: await natives.storiesUpload(bytes, fileName ?? 'story.jpg') };
				}
				const name = fileName ?? 'story.mp4';
				const uploaded = await natives.storiesUpload(bytes, name, true);
				return {
					_: 'inputMediaUploadedDocument',
					file: uploaded.file,
					mimeType: 'video/mp4',
					attributes: [
						{
							_: 'documentAttributeVideo',
							supportsStreaming: true,
							duration: uploaded.duration,
							w: uploaded.w,
							h: uploaded.h,
							...(uploaded.nosound ? { nosound: true } : {}),
						},
						{ _: 'documentAttributeFilename', fileName: name },
					],
					...(uploaded.nosound ? { nosoundVideo: true } : {}),
				};
			};

			const stories = {
				async list(peer) {
					const { input, id } = await target(peer);
					const result = await tg.call({ _: 'stories.getPeerStories', peer: input });
					return storiesOf(input, id, result.stories.stories);
				},

				get,

				archive(peer, options) {
					return page('stories.getStoriesArchive', 'tg.stories.archive', peer, options);
				},

				pinned(peer, options) {
					return page('stories.getPinnedStories', 'tg.stories.pinned', peer, options);
				},

				sources() {
					return natives.storiesSources();
				},

				async markRead(peer, maxId) {
					if (!isStoryId(maxId)) {
						throw new TypeError('tg.stories.markRead(peer, maxId): maxId is a story id');
					}
					const { input, id } = await target(peer);
					if (natives.storiesGhost(id, maxId)) {
						return false;
					}
					await tg.call({ _: 'stories.readStories', peer: input, maxId });
					natives.storiesApplyRead(id, maxId);
					return true;
				},

				async post(options) {
					if (options === null || typeof options !== 'object') {
						throw new TypeError('tg.stories.post needs an options object');
					}
					const path = (typeof options.media === 'string') ? options.media : null;
					const read = path ? await tg.fs.readBytes(path) : options.media;
					const bytes = (read instanceof ArrayBuffer) ? new Uint8Array(read) : read;
					if (!(bytes instanceof Uint8Array) && typeof bytes?._ !== 'string') {
						throw new TypeError('tg.stories.post: media must be a Uint8Array, a file path or an InputMedia');
					} else if (options.period !== undefined && (!Number.isInteger(options.period) || options.period <= 0)) {
						throw new TypeError('tg.stories.post: period is a number of seconds');
					}
					const content = (options.caption !== undefined)
						? textOf(options.caption, 'tg.stories.post')
						: { text: '', entities: [] };
					const privacyRules = await rulesOf(options.privacy ?? 'everyone', options.users, 'tg.stories.post');
					const { input, id } = await target(options.peer ?? 'me');
					const fileName = options.fileName ?? (path ? path.split(/[\\/]/).pop() : undefined);
					const media = (bytes instanceof Uint8Array)
						? await uploadedMedia(bytes, fileName)
						: bytes;
					const randomId = tg.randomId();
					const result = await tg.call({
						_: 'stories.sendStory',
						peer: input,
						media,
						privacyRules,
						randomId,
						...(content.text ? { caption: content.text } : {}),
						...(content.entities.length ? { entities: content.entities } : {}),
						...((options.period !== undefined) ? { period: options.period } : {}),
						...(options.pinned ? { pinned: true } : {}),
						...(options.protect ? { noforwards: true } : {}),
					});
					const storyId = updatesOf(result)
						.find((update) => update._ === 'updateStoryID' && update.randomId === randomId)?.id;
					return storyFrom(result, input, id, storyId, 'stories.sendStory');
				},

				async edit(storyId, options = {}) {
					if (!isStoryId(storyId)) {
						throw new TypeError('tg.stories.edit(id, options): id is a story id');
					} else if (options === null || typeof options !== 'object') {
						throw new TypeError('tg.stories.edit(id, options)');
					}
					const content = (options.caption !== undefined)
						? textOf(options.caption, 'tg.stories.edit')
						: null;
					const privacyRules = (options.privacy !== undefined)
						? await rulesOf(options.privacy, options.users, 'tg.stories.edit')
						: null;
					const { input, id } = await target(options.peer ?? 'me');
					const result = await tg.call({
						_: 'stories.editStory',
						peer: input,
						id: storyId,
						...(content ? { caption: content.text, entities: content.entities } : {}),
						...(privacyRules ? { privacyRules } : {}),
					});
					return storyFrom(result, input, id, storyId, 'stories.editStory');
				},

				async delete(ids, options = {}) {
					const list = storyIdsOf(ids, 'tg.stories.delete');
					const { input, id } = await target(options?.peer ?? 'me');
					if (!list.length) {
						return [];
					}
					const deleted = await tg.call({ _: 'stories.deleteStories', peer: input, id: list });
					natives.storiesApplyDeleted(id, deleted);
					return deleted;
				},

				async react(peer, storyId, reaction, options = {}) {
					if (!isStoryId(storyId)) {
						throw new TypeError('tg.stories.react(peer, id, reaction): id is a story id');
					}
					const value = inputReactionOf(reaction);
					const { input } = await target(peer);
					await tg.call({
						_: 'stories.sendReaction',
						peer: input,
						storyId,
						reaction: value,
						...(options?.addToRecent ? { addToRecent: true } : {}),
					});
				},

				onStory(callback) {
					if (typeof callback !== 'function') {
						throw new TypeError('tg.stories.onStory(function)');
					}
					const id = natives.storiesWatch(async (event) => {
						let story = null;
						try {
							story = await get(event.peer, event.storyId);
						} catch (error) {
							console.warn(`tg.stories.onStory: can't load story ${event.storyId}: ${error?.message ?? error}`);
							return;
						}
						if (story) {
							return callback(story);
						}
					});
					return __teleDisposer(() => natives.storiesUnregister(id));
				},

				registerStoryAction(options) {
					if (options === null || typeof options !== 'object') {
						throw new TypeError('tg.stories.registerStoryAction needs an options object');
					} else if (typeof options.text !== 'string' || !options.text.trim()) {
						throw new TypeError('tg.stories.registerStoryAction needs a text');
					} else if (options.emoji !== undefined && typeof options.emoji !== 'string') {
						throw new TypeError('tg.stories.registerStoryAction: emoji must be a string');
					} else if (typeof options.onClick !== 'function') {
						throw new TypeError('tg.stories.registerStoryAction: onClick must be a function');
					}
					const onClick = options.onClick;
					const id = natives.storiesAction(options.text, options.emoji ?? '', (context) => onClick(context), options.icon);
					return __teleDisposer(() => natives.storiesUnregister(id));
				},

				interceptStoryView(interceptor) {
					if (typeof interceptor !== 'function') {
						throw new TypeError('tg.stories.interceptStoryView(function)');
					}
					const id = natives.storiesIntercept(async ({ callId, ...view }) => {
						let verdict = 'view';
						try {
							const answer = await interceptor(view);
							if (answer === 'view' || answer === 'skip') {
								verdict = answer;
							} else if (answer !== undefined && answer !== null) {
								console.error(new TypeError("tg.stories.interceptStoryView: an interceptor must return 'view' or 'skip'"));
							}
						} catch (error) {
							console.error('tg.stories.interceptStoryView:', error);
						}
						natives.storiesAnswer(callId, verdict);
					});
					return __teleDisposer(() => natives.storiesUnregister(id));
				},
			};

			Object.defineProperty(tg, 'stories', { value: Object.freeze(stories), enumerable: true });
		},
	});
})();
