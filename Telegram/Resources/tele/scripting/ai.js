(() => {
	const KINDS = ['translate', 'summarize', 'rewrite', 'transcribe'];

	const answerOf = (value, kind) => {
		if (typeof value === 'string') {
			return { text: value, entities: [] };
		} else if (value !== null && typeof value === 'object' && typeof value.text === 'string') {
			if (value.entities !== undefined && !Array.isArray(value.entities)) {
				throw new TypeError(`tg.ai: ${kind} returned entities that aren't an array`);
			}
			return { text: value.text, entities: (kind === 'transcribe') ? [] : (value.entities ?? []) };
		}
		throw new TypeError(`tg.ai: ${kind} must return a string or { text, entities }`);
	};

	globalThis.__teleExtensions.push({
		name: 'ai',
		tg(tg, natives) {
			const ai = {
				registerProvider(provider) {
					if (provider === null || typeof provider !== 'object') {
						throw new TypeError('tg.ai.registerProvider({ translate?, summarize?, rewrite?, transcribe? })');
					}
					const handlers = {};
					let mask = 0;
					KINDS.forEach((kind, index) => {
						const handler = provider[kind];
						if (handler === undefined) {
							return;
						} else if (typeof handler !== 'function') {
							throw new TypeError(`tg.ai.registerProvider: ${kind} must be a function`);
						}
						handlers[kind] = handler;
						mask |= (1 << index);
					});
					if (!mask) {
						throw new TypeError('tg.ai.registerProvider needs translate, summarize, rewrite or transcribe');
					}
					const running = new Map();
					const run = ({ callId, kind, input }) => {
						const controller = new AbortController();
						running.set(callId, controller);
						void (async () => {
							let answer;
							try {
								const result = await Reflect.apply(handlers[kind], provider, [input, Object.freeze({ signal: controller.signal })]);
								answer = answerOf(result, kind);
								if (!answer.text.trim()) {
									throw new TypeError(`tg.ai: ${kind} returned an empty text`);
								}
							} catch (error) {
								if (!controller.signal.aborted) {
									console.error(`tg.ai ${kind}: ${error?.stack ?? error}`);
								}
								answer = { error: true };
							}
							running.delete(callId);
							if (!controller.signal.aborted) {
								natives.aiAnswer(callId, answer);
							}
						})();
					};
					const id = natives.aiRegister(mask, (payload) => {
						if (payload.kind === 'cancel') {
							running.get(payload.callId)?.abort();
							running.delete(payload.callId);
						} else if (handlers[payload.kind]) {
							run(payload);
						}
					});
					return __teleDisposer(() => natives.aiRemove(id));
				},
			};
			Object.defineProperty(tg, 'ai', { value: Object.freeze(ai), enumerable: true });
		},
	});
})();
