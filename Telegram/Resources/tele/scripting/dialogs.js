(() => {
	const kMaxResults = 20;
	const kMaxButtons = 3;
	const kKeptAnswers = 32;

	const report = (where, error) => {
		console.error(`${where}: ${error?.stack ?? error}`);
	};

	const run = (where, callback) => {
		try {
			const value = callback();
			if (value && typeof value.then === 'function') {
				value.then(undefined, (error) => report(where, error));
			}
		} catch (error) {
			report(where, error);
		}
	};

	const checkResult = (item) => {
		if (item === null || typeof item !== 'object') {
			return 'a result must be an object';
		} else if (typeof item.title !== 'string' || !item.title.trim()) {
			return 'a result needs a non-empty title';
		} else if (item.subtitle !== undefined && typeof item.subtitle !== 'string') {
			return 'subtitle must be a string';
		} else if (item.messageId !== undefined && (!Number.isSafeInteger(item.messageId) || item.messageId <= 0)) {
			return 'messageId must be a positive integer';
		} else if (item.onClick !== undefined && typeof item.onClick !== 'function') {
			return 'onClick must be a function';
		}
		return null;
	};

	globalThis.__teleExtensions.push({
		name: 'dialogs',
		tg(tg, natives, { resolvePeer }) {
			const searches = new Map();
			const answered = new Map();

			const remember = (callId, results) => {
				answered.set(callId, results);
				while (answered.size > kKeptAnswers) {
					answered.delete(answered.keys().next().value);
				}
			};

			const normalize = async (found, where) => {
				if (found === undefined || found === null) {
					return [];
				} else if (!Array.isArray(found)) {
					throw new TypeError(`${where}: search must return an array of results or nothing`);
				}
				const valid = found.filter((item) => {
					const problem = checkResult(item);
					if (problem) {
						report(where, new TypeError(problem));
					}
					return !problem;
				}).slice(0, kMaxResults);
				return Promise.all(valid.map(async (item) => {
					let peer = null;
					if (item.peer !== undefined && item.peer !== null) {
						try {
							peer = await resolvePeer(item.peer);
						} catch (error) {
							report(where, error);
						}
					}
					return {
						title: item.title,
						subtitle: item.subtitle ?? '',
						peer,
						messageId: item.messageId,
						click: typeof item.onClick === 'function',
						onClick: item.onClick,
					};
				}));
			};

			tg.ui.registerSearchProvider = (provider) => {
				if (provider === null || typeof provider !== 'object' || typeof provider.search !== 'function') {
					throw new TypeError('tg.ui.registerSearchProvider({ title, search })');
				} else if (typeof provider.title !== 'string' || !provider.title.trim()) {
					throw new TypeError('tg.ui.registerSearchProvider: title must be a non-empty string');
				}
				const where = `search provider '${provider.title.trim()}'`;
				const search = provider.search;
				const handler = (payload) => {
					const { kind, callId } = payload;
					if (kind === 'cancel') {
						searches.get(callId)?.abort();
						searches.delete(callId);
					} else if (kind === 'click') {
						const result = answered.get(callId)?.[payload.index];
						if (result?.onClick) {
							run(where, () => Reflect.apply(result.onClick, result, []));
						}
					} else if (kind === 'search') {
						const controller = new AbortController();
						searches.set(callId, controller);
						const context = (payload.chatId === undefined)
							? { signal: controller.signal }
							: { chatId: payload.chatId, signal: controller.signal };
						void (async () => {
							let results = [];
							try {
								results = await normalize(await Reflect.apply(search, provider, [payload.query, context]), where);
							} catch (error) {
								if (!controller.signal.aborted) {
									report(where, error);
								}
							}
							searches.delete(callId);
							if (controller.signal.aborted) {
								return;
							}
							remember(callId, results);
							natives.dialogsAnswer(callId, results.map(({ title, subtitle, peer, messageId, click }) => ({
								title,
								subtitle,
								peer,
								messageId,
								click,
							})));
						})();
					}
				};
				const id = natives.dialogsRegisterProvider(provider.title, handler);
				return __teleDisposer(() => natives.dialogsRemove(id));
			};

			Object.defineProperty(tg, 'interceptSearch', {
				enumerable: true,
				value: (interceptor) => {
					if (typeof interceptor !== 'function') {
						throw new TypeError('tg.interceptSearch(function)');
					}
					const handler = (payload) => {
						const { callId, results } = payload;
						void (async () => {
							let answer = null;
							try {
								const search = (payload.chatId === undefined)
									? { query: payload.query, results }
									: { query: payload.query, chatId: payload.chatId, results };
								const verdict = await interceptor(Object.freeze(search));
								if (Array.isArray(verdict)) {
									answer = verdict.map((entry) => {
										const same = results.indexOf(entry);
										const index = (same >= 0 || entry === null || typeof entry !== 'object')
											? same
											: results.findIndex((result) => result.chatId === entry.chatId && result.id === entry.id);
										if (index < 0) {
											throw new TypeError('an interceptor returns entries of results only');
										}
										return index;
									});
								} else if (verdict !== undefined && verdict !== null) {
									throw new TypeError('an interceptor returns the results to show or nothing');
								}
							} catch (error) {
								answer = null;
								report('tg.interceptSearch', error);
							}
							natives.dialogsAnswer(callId, answer);
						})();
					};
					const id = natives.dialogsInterceptSearch(handler);
					return __teleDisposer(() => natives.dialogsRemove(id));
				},
			});

			const chatsBanner = (options) => {
				const { text, icon, buttons = [], onClose } = options;
				if (typeof text !== 'string' || !text.trim()) {
					throw new TypeError('tg.ui.banner: text must be a non-empty string');
				} else if (icon !== undefined && typeof icon !== 'string') {
					throw new TypeError('tg.ui.banner: icon must be a string');
				} else if (!Array.isArray(buttons)
					|| buttons.length > kMaxButtons
					|| buttons.some((button) => button === null
						|| typeof button !== 'object'
						|| typeof button.text !== 'string'
						|| !button.text.trim()
						|| typeof button.onClick !== 'function')) {
					throw new TypeError('tg.ui.banner: buttons must be an array of { text, onClick }');
				} else if (onClose !== undefined && typeof onClose !== 'function') {
					throw new TypeError('tg.ui.banner: onClose must be a function');
				}
				const pressed = buttons.map((button) => button.onClick);
				const handler = ({ kind, index }) => {
					if (kind === 'button' && pressed[index]) {
						run('tg.ui.banner', () => Reflect.apply(pressed[index], buttons[index], []));
					} else if (kind === 'close' && onClose) {
						run('tg.ui.banner', () => Reflect.apply(onClose, options, []));
					}
				};
				const id = natives.dialogsBanner({
					text,
					icon: icon ?? '',
					buttons: buttons.map((button) => button.text),
					closable: options.closable !== false,
				}, handler);
				return __teleDisposer(() => natives.dialogsRemove(id));
			};

			const chatBanner = tg.ui.banner;
			tg.ui.banner = (options) => {
				if (options !== null && typeof options === 'object' && options.place === 'chats') {
					return chatsBanner(options);
				} else if (typeof chatBanner !== 'function') {
					throw new TeleError('unsupported', "tg.ui.banner: only place 'chats' is available");
				}
				return Reflect.apply(chatBanner, tg.ui, [options]);
			};
		},
	});
})();
