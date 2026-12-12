(() => {
	const define = (name, value) => Object.defineProperty(globalThis, name, {
		value,
		writable: true,
		configurable: true,
	});

	const slot = (target, type, self) => {
		let handler = null;
		let wrapper = null;
		return {
			get: () => handler,
			set(value) {
				if (wrapper) {
					target.removeEventListener(type, wrapper);
					wrapper = null;
				}
				handler = (typeof value === 'function') ? value : null;
				if (handler) {
					const current = handler;
					wrapper = (event) => current.call(self, event);
					target.addEventListener(type, wrapper);
				}
			},
		};
	};

	const cloned = (send) => (...args) => {
		try {
			return send(...args);
		} catch (error) {
			if (error instanceof TypeError) {
				throw new DOMException(error.message, 'DataCloneError');
			}
			throw error;
		}
	};

	class ErrorEvent extends Event {
		#message;
		#filename;
		#lineno;
		#colno;
		#error;

		constructor(type, init = undefined) {
			super(type, init);
			this.#message = String(init?.message ?? '');
			this.#filename = String(init?.filename ?? '');
			this.#lineno = Number(init?.lineno ?? 0) >>> 0;
			this.#colno = Number(init?.colno ?? 0) >>> 0;
			this.#error = init?.error;
		}
		get message() {
			return this.#message;
		}
		get filename() {
			return this.#filename;
		}
		get lineno() {
			return this.#lineno;
		}
		get colno() {
			return this.#colno;
		}
		get error() {
			return this.#error;
		}
	}
	if (globalThis.ErrorEvent === undefined) {
		define('ErrorEvent', ErrorEvent);
	}

	const located = (line) => {
		const inner = /\((.+):(\d+):(\d+)\)$/.exec(line);
		const outer = inner ? null : /^at (.+):(\d+):(\d+)$/.exec(line);
		const match = inner ?? outer;
		return (match && !match[1].startsWith('<'))
			? { filename: match[1], lineno: Number(match[2]), colno: Number(match[3]) }
			: null;
	};

	const describe = (error) => {
		const message = 'Uncaught ' + ((error instanceof Error)
			? (error.name + ': ' + error.message)
			: __teleFormat(error));
		const stack = (error instanceof Error && typeof error.stack === 'string')
			? error.stack
			: '';
		for (const line of stack.split('\n')) {
			const place = located(line.trim());
			if (place) {
				return { message, ...place };
			}
		}
		return { message, filename: '', lineno: 0, colno: 0 };
	};

	globalThis.__teleExtensions.push({
		name: 'worker',
		globals(natives) {
			const post = cloned(natives.workerPost);
			class Worker extends EventTarget {
				#id = 0;
				#label = '';
				#handlers;

				constructor(path, options = undefined) {
					super();
					const href = (path instanceof URL) ? path.href : String(path);
					const name = (options?.name === undefined) ? '' : String(options.name);
					this.#label = name || href.slice(href.lastIndexOf('/') + 1);
					this.#handlers = {
						message: slot(this, 'message', this),
						messageerror: slot(this, 'messageerror', this),
						error: slot(this, 'error', this),
					};
					this.#id = natives.workerStart(href, name, (packet) => this.#receive(packet));
				}
				postMessage(data) {
					post(this.#id, data);
				}
				terminate() {
					natives.workerTerminate(this.#id);
				}
				get onmessage() {
					return this.#handlers.message.get();
				}
				set onmessage(value) {
					this.#handlers.message.set(value);
				}
				get onmessageerror() {
					return this.#handlers.messageerror.get();
				}
				set onmessageerror(value) {
					this.#handlers.messageerror.set(value);
				}
				get onerror() {
					return this.#handlers.error.get();
				}
				set onerror(value) {
					this.#handlers.error.set(value);
				}
				#receive(packet) {
					if (packet.type !== 'error') {
						this.dispatchEvent(new MessageEvent(packet.type, { data: packet.data }));
						return;
					}
					const event = new globalThis.ErrorEvent('error', {
						cancelable: true,
						message: packet.message,
						filename: packet.filename,
						lineno: packet.lineno,
						colno: packet.colno,
					});
					this.dispatchEvent(event);
					if (!event.defaultPrevented) {
						console.error('[worker ' + this.#label + '] ' + packet.message
							+ (packet.filename
								? (' at ' + packet.filename + ':' + packet.lineno + ':' + packet.colno)
								: ''));
					}
				}
			}
			define('Worker', Worker);
		},
		scope(natives) {
			for (const extension of globalThis.__teleExtensions) {
				if (extension.name !== 'intl' && extension.name !== 'web') {
					continue;
				}
				try {
					extension.globals?.(natives);
				} catch (error) {
					console.error(`${extension.name} is unavailable in this worker:`, error);
				}
			}
			const target = new EventTarget();
			const handlers = {
				message: slot(target, 'message', globalThis),
				messageerror: slot(target, 'messageerror', globalThis),
			};
			const post = cloned(natives.workerScopePost);
			define('self', globalThis);
			Object.defineProperty(globalThis, 'name', {
				value: natives.workerScopeName,
				configurable: true,
				enumerable: true,
			});
			define('postMessage', (data) => {
				post(data);
			});
			define('close', () => natives.workerScopeClose());
			define('reportError', (error) => {
				natives.workerScopeReport(error);
			});
			define('addEventListener', (type, listener, options) => {
				target.addEventListener(type, listener, options);
			});
			define('removeEventListener', (type, listener, options) => {
				target.removeEventListener(type, listener, options);
			});
			define('dispatchEvent', (event) => target.dispatchEvent(event));
			for (const type of ['message', 'messageerror']) {
				Object.defineProperty(globalThis, 'on' + type, {
					get: () => handlers[type].get(),
					set: (value) => handlers[type].set(value),
					configurable: true,
					enumerable: true,
				});
			}
			return {
				dispatch: (type, data) => {
					target.dispatchEvent(new MessageEvent(type, { data }));
				},
				describe,
			};
		},
	});
})();
