(() => {
	const Base = globalThis.Event;
	const define = (name, value) => Object.defineProperty(globalThis, name, {
		value,
		writable: true,
		configurable: true,
	});
	const tag = (target, name) => Object.defineProperty(target.prototype, Symbol.toStringTag, {
		value: name,
		configurable: true,
	});
	const dictionary = (what, init) => {
		if (init === undefined || init === null) {
			return {};
		} else if (typeof init !== 'object' && typeof init !== 'function') {
			throw new TypeError(`${what}: the init argument must be an object`);
		}
		return init;
	};

	if (typeof Base === 'function' && typeof globalThis.MessageEvent !== 'function') {
		class MessageEvent extends Base {
			#data;
			#origin;
			#lastEventId;
			#source;
			#ports;

			constructor(type, init = undefined) {
				if (arguments.length < 1) {
					throw new TypeError('MessageEvent: the type argument is required');
				}
				const options = dictionary('MessageEvent', init);
				super(type, options);
				this.#data = (options.data === undefined) ? null : options.data;
				this.#origin = (options.origin === undefined) ? '' : String(options.origin);
				this.#lastEventId = (options.lastEventId === undefined)
					? ''
					: String(options.lastEventId);
				this.#source = options.source ?? null;
				this.#ports = Object.freeze((options.ports === undefined) ? [] : [...options.ports]);
			}

			get data() {
				return this.#data;
			}

			get origin() {
				return this.#origin;
			}

			get lastEventId() {
				return this.#lastEventId;
			}

			get source() {
				return this.#source;
			}

			get ports() {
				return this.#ports;
			}
		}
		tag(MessageEvent, 'MessageEvent');
		define('MessageEvent', MessageEvent);
	}

	if (typeof Base === 'function' && typeof globalThis.CloseEvent !== 'function') {
		class CloseEvent extends Base {
			#code;
			#reason;
			#wasClean;

			constructor(type, init = undefined) {
				if (arguments.length < 1) {
					throw new TypeError('CloseEvent: the type argument is required');
				}
				const options = dictionary('CloseEvent', init);
				super(type, options);
				this.#code = (options.code === undefined) ? 0 : (Number(options.code) & 0xFFFF);
				this.#reason = (options.reason === undefined) ? '' : String(options.reason);
				this.#wasClean = Boolean(options.wasClean);
			}

			get code() {
				return this.#code;
			}

			get reason() {
				return this.#reason;
			}

			get wasClean() {
				return this.#wasClean;
			}
		}
		tag(CloseEvent, 'CloseEvent');
		define('CloseEvent', CloseEvent);
	}

	if (!globalThis.__teleExtensions) {
		return;
	}

	globalThis.__teleExtensions.push({
		name: 'websocket',
		globals(natives) {
			const Target = globalThis.EventTarget;
			const Message = globalThis.MessageEvent;
			const Close = globalThis.CloseEvent;
			const Plain = globalThis.Event;
			const Exception = globalThis.DOMException;
			const Address = globalThis.URL;
			const listen = Target.prototype.addEventListener;
			const unlisten = Target.prototype.removeEventListener;
			const dispatch = Target.prototype.dispatchEvent;
			const encoder = new TextEncoder();
			const token = /^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$/;
			const states = { CONNECTING: 0, OPEN: 1, CLOSING: 2, CLOSED: 3 };

			class WebSocket extends Target {
				#id = 0;
				#url = '';
				#origin = '';
				#protocol = '';
				#readyState = 0;
				#discarded = 0;
				#handlers = new Map();

				static {
					for (const type of ['open', 'message', 'error', 'close']) {
						Object.defineProperty(this.prototype, `on${type}`, {
							get() {
								return this.#handlers.get(type)?.value ?? null;
							},
							set(value) {
								this.#handle(type, value);
							},
							enumerable: true,
							configurable: true,
						});
					}
				}

				constructor(url, protocols = undefined, options = undefined) {
					if (arguments.length < 1) {
						throw new TypeError('WebSocket: the url argument is required');
					}
					if (protocols !== null
						&& typeof protocols === 'object'
						&& typeof protocols[Symbol.iterator] !== 'function') {
						options = protocols;
						protocols = protocols.protocols;
					}
					const signal = __teleSignal.check(options?.signal, 'WebSocket');
					signal?.throwIfAborted();
					super();
					const text = String(url);
					let parsed;
					try {
						parsed = new Address(text);
					} catch (error) {
						if (!(error instanceof TypeError)) {
							throw error;
						}
						throw new Exception(`WebSocket: '${text}' is not a valid url`, 'SyntaxError');
					}
					let href = parsed.href;
					if (parsed.protocol === 'http:' || parsed.protocol === 'https:') {
						href = ((parsed.protocol === 'http:') ? 'ws:' : 'wss:')
							+ href.slice(parsed.protocol.length);
					} else if (parsed.protocol !== 'ws:' && parsed.protocol !== 'wss:') {
						throw new Exception(
							`WebSocket: the url scheme must be ws or wss, not '${parsed.protocol.slice(0, -1)}'`,
							'SyntaxError');
					}
					if (href.includes('#')) {
						throw new Exception('WebSocket: the url must not have a fragment', 'SyntaxError');
					}
					const list = (protocols === undefined)
						? []
						: (typeof protocols === 'object'
							&& protocols !== null
							&& typeof protocols[Symbol.iterator] === 'function')
						? Array.from(protocols, String)
						: [String(protocols)];
					const seen = new Set();
					for (const protocol of list) {
						if (!token.test(protocol) || seen.has(protocol)) {
							throw new Exception(
								`WebSocket: '${protocol}' is not a valid or unique subprotocol`,
								'SyntaxError');
						}
						seen.add(protocol);
					}
					const target = new Address(href);
					this.#url = href;
					this.#origin = (target.origin && target.origin !== 'null')
						? target.origin
						: `${target.protocol}//${target.host}`;
					this.#id = natives.websocketOpen(href, list, (event) => this.#receive(event));
					if (signal) {
						const abort = () => this.close(1000);
						__teleSignal.follow(signal, abort);
						listen.call(this, 'close', () => __teleSignal.unfollow(signal, abort), { once: true });
					}
				}

				get url() {
					return this.#url;
				}

				get protocol() {
					return this.#protocol;
				}

				get extensions() {
					return '';
				}

				get readyState() {
					return this.#readyState;
				}

				get bufferedAmount() {
					const live = (this.#readyState === 3) ? 0 : natives.websocketBuffered(this.#id);
					return live + this.#discarded;
				}

				get binaryType() {
					return 'arraybuffer';
				}

				set binaryType(value) {
					if (String(value) === 'blob') {
						throw new Exception(
							"WebSocket: binaryType 'blob' is not supported, binary messages arrive as ArrayBuffer",
							'NotSupportedError');
					}
				}

				send(data) {
					if (arguments.length < 1) {
						throw new TypeError('WebSocket: send needs the data argument');
					} else if (this.#readyState === 0) {
						throw new Exception('WebSocket: send() while still connecting', 'InvalidStateError');
					}
					const payload = (data instanceof ArrayBuffer)
						? data
						: ArrayBuffer.isView(data)
						? new Uint8Array(data.buffer, data.byteOffset, data.byteLength)
						: String(data).toWellFormed();
					if (this.#readyState !== 1 || !natives.websocketSend(this.#id, payload)) {
						this.#discarded += (typeof payload === 'string')
							? encoder.encode(payload).length
							: payload.byteLength;
					}
				}

				close(code = undefined, reason = undefined) {
					let number = 0;
					if (code !== undefined) {
						const value = Number(code);
						number = Number.isNaN(value) ? 0 : Math.min(65535, Math.max(0, Math.round(value)));
						if (number !== 1000 && (number < 3000 || number > 4999)) {
							throw new Exception(
								`WebSocket: the close code must be 1000 or 3000-4999, not ${number}`,
								'InvalidAccessError');
						}
					}
					const text = (reason === undefined) ? '' : String(reason).toWellFormed();
					if (encoder.encode(text).length > 123) {
						throw new Exception('WebSocket: the close reason is over 123 bytes', 'SyntaxError');
					} else if (this.#readyState >= 2) {
						return;
					}
					this.#readyState = 2;
					natives.websocketClose(this.#id, number, text);
				}

				#handle(type, value) {
					const handler = (typeof value === 'function') ? value : null;
					const current = this.#handlers.get(type);
					if (!handler) {
						if (current) {
							this.#handlers.delete(type);
							unlisten.call(this, type, current.listener);
						}
						return;
					} else if (current) {
						current.value = handler;
						return;
					}
					const entry = { value: handler, listener: null };
					entry.listener = (event) => entry.value.call(this, event);
					this.#handlers.set(type, entry);
					listen.call(this, type, entry.listener);
				}

				#receive(event) {
					switch (event.type) {
					case 'open':
						if (this.#readyState !== 0) {
							return;
						}
						this.#readyState = 1;
						this.#protocol = event.protocol;
						dispatch.call(this, new Plain('open'));
						return;
					case 'message':
						if (this.#readyState !== 1) {
							return;
						}
						dispatch.call(this, new Message('message', {
							data: event.data,
							origin: this.#origin,
						}));
						return;
					case 'error':
						this.#readyState = 3;
						dispatch.call(this, new Plain('error'));
						return;
					case 'close':
						this.#readyState = 3;
						dispatch.call(this, new Close('close', {
							code: event.code,
							reason: event.reason,
							wasClean: event.wasClean,
						}));
						return;
					}
				}
			}

			for (const [name, value] of Object.entries(states)) {
				Object.defineProperty(WebSocket, name, { value, enumerable: true });
				Object.defineProperty(WebSocket.prototype, name, { value, enumerable: true });
			}
			tag(WebSocket, 'WebSocket');
			define('WebSocket', WebSocket);
		},
	});
})();
