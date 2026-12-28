#include "tele/scripting/tele_script_engine.h"

#include "tele/scripting/tele_script_extensions.h"
#include "tele/scripting/tele_script_guard.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_pause.h"
#include "tele/scripting/tele_script_worker.h"

#include "base/debug_log.h"
#include "base/platform/base_platform_info.h"
#include "base/random.h"
#include "settings.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDataStream>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QMessageAuthenticationCode>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QThread>

namespace Tele::Scripting {
namespace {

constexpr auto kMemoryLimit = std::size_t(::Platform::IsMobile() ? 64 : 256)
	* 1024
	* 1024;
#if defined _MSC_VER && defined _DEBUG
// an unoptimized msvc JS_CallInternal frame is ~25 KB: 256 KB left scripts 9 calls deep
constexpr auto kStackLimit = std::size_t(2 * 1024 * 1024);
#else // _MSC_VER && _DEBUG
constexpr auto kStackLimit = std::size_t(256 * 1024);
#endif // _MSC_VER && _DEBUG
constexpr auto kStripStackLimit = std::size_t(8 * 1024 * 1024);
constexpr auto kStripThreadStack = uint(16 * 1024 * 1024);
constexpr auto kLoadBudget = crl::time(::Platform::IsMobile() ? 500 : 3000);
constexpr auto kDrainBudget = crl::time(::Platform::IsMobile() ? 250 : 1000);
constexpr auto kTimerBudget = crl::time(::Platform::IsMobile() ? 250 : 500);
constexpr auto kStripBudget = crl::time(20000);
constexpr auto kStripNowBudget = crl::time(500);
constexpr auto kStripMemoryLimit = std::size_t(256) * 1024 * 1024;
constexpr auto kMaxSourceSize = qint64(4 * 1024 * 1024);
constexpr auto kMaxStripped = 400;
constexpr auto kMaxLogText = std::size_t(::Platform::IsMobile()
	? 4 * 1024
	: std::numeric_limits<int>::max());
constexpr auto kMaxLogValues = std::size_t(::Platform::IsMobile()
	? 32 * 1024
	: std::numeric_limits<int>::max());
constexpr auto kMinInterval = crl::time(10);
constexpr auto kMaxJobs = 100000;
constexpr auto kMaxTimedHooks = 512;
constexpr auto kOverloadWindow = crl::time(10000);
constexpr auto kOverloadBusy = crl::time(2000);
constexpr auto kOverloadOverruns = 2;
constexpr auto kSlowCall = crl::profile_time(50'000);

constexpr auto kModuleExports = std::array<std::pair<const char*, const char*>, 3>{ {
	{ "Message", "__teleMessage" },
	{ "md", "__teleMd" },
	{ "html", "__teleHtml" },
} };

constexpr auto kPrelude = R"js((() => {
	const seen = new WeakSet();
	const hex = (bytes) => Array.from(
		bytes.subarray(0, 32),
		(byte) => byte.toString(16).padStart(2, '0')).join('')
		+ (bytes.length > 32 ? '\u2026' : '');
	const format = (value, depth) => {
		if (typeof value === 'string') {
			return depth ? JSON.stringify(value) : value;
		} else if (typeof value === 'bigint') {
			return value + 'n';
		} else if (typeof value === 'function') {
			return '[function ' + (value.name || 'anonymous') + ']';
		} else if (value === null || typeof value !== 'object') {
			return String(value);
		} else if (value instanceof Error) {
			return value.name + ': ' + value.message
				+ (value.stack ? '\n' + value.stack : '');
		} else if (value instanceof Uint8Array) {
			return 'Uint8Array(' + value.length + ') ' + hex(value);
		} else if (seen.has(value)) {
			return '[circular]';
		} else if (depth > 6) {
			return Array.isArray(value) ? '[\u2026]' : '{\u2026}';
		}
		seen.add(value);
		try {
			if (Array.isArray(value)) {
				return '[' + value.map((item) => format(item, depth + 1)).join(', ') + ']';
			}
			return '{ ' + Object.keys(value).map(
				(key) => key + ': ' + format(value[key], depth + 1)).join(', ') + ' }';
		} finally {
			seen.delete(value);
		}
	};
	Object.defineProperty(globalThis, '__teleFormat', {
		value: (...args) => args.map((arg) => format(arg, 0)).join(' '),
	});
	class TeleError extends Error {
		constructor(code, message, grant) {
			super(message);
			this.name = 'TeleError';
			this.code = code;
			if (grant !== undefined) {
				this.grant = grant;
			}
		}
	}
	class RpcError extends Error {
		constructor(code, type) {
			super(type);
			this.name = 'RpcError';
			this.code = code;
			this.type = type;
			const flood = /^(?:FLOOD_WAIT|FLOOD_PREMIUM_WAIT|SLOWMODE_WAIT)_(\d+)$/
				.exec(type);
			if (flood) {
				this.seconds = Number(flood[1]);
			}
		}
	}
	const hidden = (name, value) => Object.defineProperty(globalThis, name, {
		value,
	});
	hidden('__teleTeleError', TeleError);
	hidden('__teleRpcError', RpcError);
	globalThis.TeleError = TeleError;
	globalThis.RpcError = RpcError;
	hidden('__teleDisposer', (release) => {
		let done = false;
		const dispose = () => {
			if (!done) {
				done = true;
				release();
			}
		};
		dispose[Symbol.dispose] = dispose;
		return dispose;
	});
	const sourceColumn = globalThis.__teleSourceColumn;
	Error.prepareStackTrace = (error, sites) => sites.map((site) => {
		const file = site.getFileName() ?? '<null>';
		const line = site.getLineNumber();
		const where = (line === null)
			? file
			: (file + ':' + line + ':'
				+ sourceColumn(file, line, site.getColumnNumber()));
		if (site.getFunction() === null) {
			return '    at ' + where + '\n';
		}
		return '    at ' + (site.getFunctionName() || '<anonymous>')
			+ (site.isNative() ? ' (native)' : (' (' + where + ')')) + '\n';
	}).join('');
	hidden('__teleCommonJs', (body, file) => {
		const module = { exports: {}, id: file, filename: file, loaded: false };
		const require = (name) => {
			throw new Error(`require('${name}') in ${file}: tele runs a commonjs `
				+ 'file only on its own and can\'t require() other modules; '
				+ 'import an es module build of the package instead');
		};
		body.call(
			module.exports,
			module.exports,
			require,
			module,
			file,
			file.slice(0, file.lastIndexOf('/')));
		module.loaded = true;
		const result = module.exports;
		return (result !== null
			&& typeof result === 'object'
			&& result.__esModule === true
			&& 'default' in result)
			? result.default
			: result;
	});
)js" R"js(

	const placeholder = (update) => {
		if (typeof update.qts === 'number') {
			return undefined;
		} else if (typeof update.pts !== 'number'
			|| typeof update.ptsCount !== 'number') {
			return null;
		}
		const channelId = update.channelId
			?? update.message?.peerId?.channelId;
		return (channelId !== undefined)
			? {
				_: 'updateDeleteChannelMessages',
				channelId,
				messages: [],
				pts: update.pts,
				ptsCount: update.ptsCount,
			}
			: {
				_: 'updateDeleteMessages',
				messages: [],
				pts: update.pts,
				ptsCount: update.ptsCount,
			};
	};
	hidden('__teleMiddleware', async (fn, request, method, forward) => {
		let called = false;
		const context = { request, method };
		const next = (replacement) => {
			if (called) {
				throw new TypeError('next() can only be called once');
			}
			const pending = forward(
				(replacement === undefined) ? context.request : replacement);
			called = true;
			pending.catch(() => {});
			return pending;
		};
		let result;
		try {
			result = await fn(context, next);
		} catch (error) {
			return (error instanceof RpcError)
				? { kind: 'error', value: error }
				: { kind: 'throw', value: error };
		}
		if (result === undefined) {
			return { kind: called ? 'next' : 'nothing' };
		} else if (result === null) {
			return { kind: 'null' };
		} else if (result instanceof RpcError) {
			return { kind: 'error', value: result };
		}
		return { kind: 'value', value: result };
	});

	const service = 777000n;
	const fromService = (message) => (message?.fromId?.userId === service)
		|| (message?.peerId?.userId === service);
	hidden('__teleRunUpdates', async (container, handlers, fault, options) => {
		let changed = false;
		const hide = (update) => !options.unfiltered
			&& ((update._ === 'updateServiceNotification')
				|| (update._ === 'updateDraftMessage' && !options.drafts)
				|| fromService(update.message)
				|| (update._ === 'updateShortMessage'
					&& update.userId === service));
		const verdict = async (update) => {
			if (hide(update)) {
				return 'deliver';
			}
			const list = [
				...(handlers[update._] ?? []),
				...(handlers['*'] ?? []),
			];
			if (!list.length) {
				return 'deliver';
			}
			changed = true;
			for (const handler of list) {
				let result;
				try {
					result = await handler({ update });
				} catch (error) {
					fault('interceptUpdate ' + update._, error);
					continue;
				}
				if (result === 'drop') {
					return 'drop';
				} else if (result !== 'deliver') {
					fault('interceptUpdate ' + update._, new TypeError(
						"an update interceptor must return 'deliver' or 'drop'"));
				}
			}
			return 'deliver';
		};
		const filter = async (list) => {
			const result = [];
			for (const update of list) {
				if (await verdict(update) !== 'drop') {
					result.push(update);
					continue;
				}
				const replacement = placeholder(update);
				if (replacement === undefined) {
					fault('interceptUpdate ' + update._, new TypeError(
						"updates with qts can't be dropped, delivered as is"));
					result.push(update);
				} else if (replacement !== null) {
					result.push(replacement);
				}
			}
			return result;
		};
		const messages = async (list, type) => {
			const result = [];
			for (const message of list) {
				const update = { _: type, message, pts: 0, ptsCount: 0 };
				if (await verdict(update) !== 'drop') {
					result.push(update.message);
				}
			}
			return result;
		};
		switch (container._) {
		case 'updates':
		case 'updatesCombined':
			container.updates = await filter(container.updates);
			break;
		case 'updateShort': {
			const list = await filter([container.update]);
			if (!list.length) {
				return {
					changed: true,
					value: {
						_: 'updates',
						updates: [],
						users: [],
						chats: [],
						date: container.date,
						seq: 0,
					},
				};
			}
			container.update = list[0];
		} break;
		case 'updateShortMessage':
		case 'updateShortChatMessage':
		case 'updateShortSentMessage':
			if (await verdict(container) === 'drop') {
				return {
					changed: true,
					value: {
						_: 'updateShort',
						update: placeholder(container),
						date: container.date,
					},
				};
			}
			break;
		case 'updates.difference':
		case 'updates.differenceSlice':
			container.newMessages = await messages(
				container.newMessages,
				'updateNewMessage');
			container.otherUpdates = await filter(container.otherUpdates);
			break;
		case 'updates.channelDifference':
			container.newMessages = await messages(
				container.newMessages,
				'updateNewChannelMessage');
			container.otherUpdates = await filter(container.otherUpdates);
			break;
		}
		return { changed, value: container };
	});

	Object.defineProperty(globalThis, '__teleInspect', {
		value: (value) => format(value, 1),
	});

	const classPattern = /^class[\s{]/;
	const walker = (limit, text) => {
		let budget = limit;
		const stack = new Set();
		const read = (object, key) => {
			try {
				return [true, object[key]];
			} catch (error) {
				return [false, error];
			}
		};
		const walk = (value, depth) => {
			if (--budget < 0) {
				return ['\u2026'];
			}
			switch (typeof value) {
			case 'string':
				return (value.length > text)
					? ['s', value.slice(0, text), value.length - text]
					: ['s', value];
			case 'number':
				return ['n', Number.isFinite(value) ? value : String(value)];
			case 'bigint':
				return ['b', value.toString()];
			case 'boolean':
				return ['t', value];
			case 'undefined':
				return ['u'];
			case 'symbol':
				return ['y', value.toString()];
			case 'function': {
				let source = '';
				try {
					source = Function.prototype.toString.call(value);
				} catch {
				}
				return ['f', value.name || '', classPattern.test(source)];
			}
			}
			if (value === null) {
				return ['l'];
			} else if (stack.has(value)) {
				return ['c'];
			} else if (depth > 12) {
				return ['\u2026'];
			} else if (value instanceof Uint8Array) {
				return ['x', value.length, hex(value)];
			} else if (value instanceof Date) {
				return ['d', Number.isNaN(value.getTime())
					? 'Invalid Date'
					: value.toISOString()];
			} else if (value instanceof Error) {
				return ['e', value.name + ': ' + value.message, value.stack ?? ''];
			} else if (value instanceof RegExp) {
				return ['r', String(value)];
			} else if (value instanceof Promise) {
				return ['p'];
			}
			stack.add(value);
			try {
				if (Array.isArray(value) || ArrayBuffer.isView(value)) {
					const count = Math.min(value.length, 200);
					const items = [];
					for (let i = 0; i < count && budget > 0; ++i) {
						items.push([String(i), walk(value[i], depth + 1)]);
					}
					const name = Array.isArray(value)
						? 'Array'
						: value.constructor.name;
					return ['a', name + '(' + value.length + ')', items,
						value.length - items.length];
				} else if (value instanceof Map || value instanceof Set) {
					const items = [];
					let index = 0;
					for (const entry of value) {
						if (index++ >= 200 || budget <= 0) {
							break;
						}
						items.push((value instanceof Map)
							? [walk(entry[0], depth + 1), walk(entry[1], depth + 1)]
							: [walk(entry, depth + 1)]);
					}
					const name = (value instanceof Map ? 'Map' : 'Set')
						+ '(' + value.size + ')';
					return ['m', name, items, value.size - items.length];
				}
				const keys = Object.keys(value);
				const label = (typeof value._ === 'string')
					? value._
					: (Object.getPrototypeOf(value) === null)
					? 'Object'
					: (value.constructor?.name || 'Object');
				const entries = [];
				for (const key of keys) {
					if (entries.length >= 200 || budget <= 0) {
						break;
					}
					const [ok, item] = read(value, key);
					entries.push([key, ok
						? walk(item, depth + 1)
						: ['!', String(item?.message ?? item)]]);
				}
				return ['o', label, entries, keys.length - entries.length];
			} finally {
				stack.delete(value);
			}
		};
		return walk;
	};
	Object.defineProperty(globalThis, '__teleTree', {
		value: (value) => JSON.stringify(walker(6000, 20000)(value, 0)),
	});
	Object.defineProperty(globalThis, '__teleValues', {
		value: (...args) => {
			const walk = walker(1500, 2000);
			return JSON.stringify(args.map((arg) => walk(arg, 0)));
		},
	});

	const marker = '\u0000';
	const encode = (value, seen) => {
		switch (typeof value) {
		case 'string':
		case 'boolean':
			return value;
		case 'number':
			if (!Number.isFinite(value)) {
				throw new TypeError('tg.storage keeps only finite numbers');
			}
			return value;
		case 'bigint':
			return { [marker + 'n']: value.toString() };
		case 'object':
			break;
		default:
			throw new TypeError("tg.storage can't keep a " + typeof value);
		}
		if (value === null) {
			return null;
		} else if (value instanceof Uint8Array) {
			return { [marker + 'b']: value.toBase64() };
		} else if (seen.has(value)) {
			throw new TypeError("tg.storage can't keep cycles");
		}
		seen.add(value);
		try {
			if (Array.isArray(value)) {
				return value.map((item) => (item === undefined)
					? null
					: encode(item, seen));
			}
			const proto = Object.getPrototypeOf(value);
			if (proto !== Object.prototype && proto !== null) {
				throw new TypeError('tg.storage keeps only plain objects, not '
					+ (value.constructor?.name ?? 'this one'));
			}
			const result = {};
			for (const [key, item] of Object.entries(value)) {
				if (item !== undefined) {
					result[key.startsWith(marker) ? (marker + key) : key]
						= encode(item, seen);
				}
			}
			return result;
		} finally {
			seen.delete(value);
		}
	};
	const decode = (value) => {
		if (Array.isArray(value)) {
			return value.map(decode);
		} else if (value === null || typeof value !== 'object') {
			return value;
		}
		const keys = Object.keys(value);
		if (keys.length === 1 && keys[0] === marker + 'n') {
			return BigInt(value[keys[0]]);
		} else if (keys.length === 1 && keys[0] === marker + 'b') {
			return Uint8Array.fromBase64(value[keys[0]]);
		}
		const result = {};
		for (const key of keys) {
			result[key.startsWith(marker) ? key.slice(1) : key]
				= decode(value[key]);
		}
		return result;
	};
	Object.defineProperty(globalThis, '__teleStore', {
		value: (value) => JSON.stringify(encode(value, new Set())),
	});
	Object.defineProperty(globalThis, '__teleLoad', {
		value: (text) => decode(JSON.parse(text)),
	});

)js" R"js(	const bytesOf = (input) => ArrayBuffer.isView(input)
		? new Uint8Array(input.buffer, input.byteOffset, input.byteLength)
		: new Uint8Array(input);
	const HASHES = { 'SHA-1': 'sha1', 'SHA-256': 'sha256', 'SHA-384': 'sha384', 'SHA-512': 'sha512' };
	const hashTitle = (algorithm) => {
		const name = String((typeof algorithm === 'string') ? algorithm : algorithm?.name).toUpperCase();
		if (HASHES[name] === undefined) {
			throw new TypeError('the hash is SHA-1, SHA-256, SHA-384 or SHA-512');
		}
		return name;
	};
	const hmacKeys = new WeakMap();
	class TextEncoder {
		get encoding() {
			return 'utf-8';
		}
		encode(input = '') {
			return __teleUtf8Encode(String(input));
		}
	}
	const completeUtf8 = (bytes) => {
		let start = bytes.length - 1;
		while (start >= 0 && start > bytes.length - 4 && (bytes[start] & 0xc0) === 0x80) {
			--start;
		}
		if (start < 0) {
			return bytes.length;
		}
		const lead = bytes[start];
		const need = (lead >= 0xf0) ? 4 : (lead >= 0xe0) ? 3 : (lead >= 0xc0) ? 2 : 1;
		return (bytes.length - start < need) ? start : bytes.length;
	};
	class TextDecoder {
		#fatal;
		#ignoreBOM;
		#pending = null;
		constructor(label = 'utf-8', options = {}) {
			if (!/^utf-?8$/i.test(String(label).trim())) {
				throw new RangeError('TextDecoder only knows utf-8');
			}
			this.#fatal = !!options?.fatal;
			this.#ignoreBOM = !!options?.ignoreBOM;
		}
		get encoding() {
			return 'utf-8';
		}
		get fatal() {
			return this.#fatal;
		}
		get ignoreBOM() {
			return this.#ignoreBOM;
		}
		decode(input, options) {
			let bytes = (input === undefined) ? new Uint8Array(0) : bytesOf(input);
			if (this.#pending) {
				const joined = new Uint8Array(this.#pending.length + bytes.length);
				joined.set(this.#pending);
				joined.set(bytes, this.#pending.length);
				bytes = joined;
				this.#pending = null;
			}
			if (options?.stream) {
				const end = completeUtf8(bytes);
				if (end < bytes.length) {
					this.#pending = bytes.slice(end);
					bytes = bytes.subarray(0, end);
				}
			}
			return bytes.length ? __teleUtf8Decode(bytes, this.#fatal) : '';
		}
	}
	globalThis.TextEncoder = TextEncoder;
	globalThis.TextDecoder = TextDecoder;
	globalThis.crypto = {
		getRandomValues(array) {
			if (!ArrayBuffer.isView(array)
				|| array instanceof DataView
				|| array instanceof Float16Array
				|| array instanceof Float32Array
				|| array instanceof Float64Array) {
				throw new TypeError(
					'crypto.getRandomValues needs an integer typed array');
			} else if (array.byteLength > 65536) {
				throw new RangeError(
					'crypto.getRandomValues fills at most 65536 bytes');
			}
			__teleRandomFill(bytesOf(array));
			return array;
		},
		randomUUID() {
			const bytes = new Uint8Array(16);
			__teleRandomFill(bytes);
			bytes[6] = (bytes[6] & 0x0f) | 0x40;
			bytes[8] = (bytes[8] & 0x3f) | 0x80;
			const hex = [...bytes].map((byte) => byte.toString(16).padStart(2, '0')).join('');
			return `${hex.slice(0, 8)}-${hex.slice(8, 12)}-${hex.slice(12, 16)}-${hex.slice(16, 20)}-${hex.slice(20)}`;
		},
		subtle: Object.freeze({
			async digest(algorithm, data) {
				return __teleDigest(HASHES[hashTitle(algorithm)], bytesOf(data)).buffer;
			},
			async importKey(format, keyData, algorithm, extractable, usages) {
				if (format !== 'raw' || algorithm?.name !== 'HMAC') {
					throw new TypeError("crypto.subtle.importKey supports 'raw' HMAC keys");
				}
				const key = Object.freeze({
					type: 'secret',
					extractable: Boolean(extractable),
					algorithm: Object.freeze({ name: 'HMAC', hash: Object.freeze({ name: hashTitle(algorithm.hash) }) }),
					usages: Object.freeze([...(usages ?? [])]),
				});
				hmacKeys.set(key, { hash: HASHES[hashTitle(algorithm.hash)], raw: bytesOf(keyData).slice() });
				return key;
			},
			async sign(algorithm, key, data) {
				const known = hmacKeys.get(key);
				if (!known || ((typeof algorithm === 'string') ? algorithm : algorithm?.name) !== 'HMAC') {
					throw new TypeError('crypto.subtle.sign needs an HMAC key from importKey');
				}
				return __teleHmac(known.hash, known.raw, bytesOf(data)).buffer;
			},
			async verify(algorithm, key, signature, data) {
				const expected = new Uint8Array(await this.sign(algorithm, key, data));
				const given = bytesOf(signature);
				let difference = expected.length ^ given.length;
				for (let i = 0; i < expected.length; ++i) {
					difference |= expected[i] ^ (given[i] ?? 0);
				}
				return difference === 0;
			},
		}),
	};
})();
)js";

[[nodiscard]] QString LogText(const char *data, std::size_t size) {
	if (size <= kMaxLogText) {
		return QString::fromUtf8(data, int(size));
	}
	auto till = kMaxLogText;
	while (till > 0
		&& (static_cast<unsigned char>(data[till]) >> 6) == 0x2) {
		--till;
	}
	return QString::fromUtf8(data, int(till)) + QChar(0x2026);
}

[[nodiscard]] bool ValidUtf8(const char *data, std::size_t size) {
	auto i = std::size_t();
	while (i < size) {
		const auto c = static_cast<unsigned char>(data[i]);
		const auto length = (c < 0x80) ? 1
			: ((c >> 5) == 0x6) ? 2
			: ((c >> 4) == 0xE) ? 3
			: ((c >> 3) == 0x1E) ? 4
			: 0;
		if (!length || i + length > size) {
			return false;
		}
		for (auto j = 1; j != length; ++j) {
			if ((static_cast<unsigned char>(data[i + j]) >> 6) != 0x2) {
				return false;
			}
		}
		i += length;
	}
	return true;
}

JSValue Utf8Encode(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	auto size = std::size_t();
	const auto text = JS_ToCStringLen(ctx, &size, argv[0]);
	if (!text) {
		return JS_EXCEPTION;
	}
	auto result = JS_NewUint8ArrayCopy(
		ctx,
		reinterpret_cast<const uint8_t*>(text),
		size);
	JS_FreeCString(ctx, text);
	return result;
}

JSValue Utf8Decode(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	auto size = std::size_t();
	const auto data = JS_GetUint8Array(ctx, &size, argv[0]);
	if (!data && size) {
		return JS_EXCEPTION;
	}
	const auto raw = reinterpret_cast<const char*>(data);
	if (argc > 1 && JS_ToBool(ctx, argv[1]) && !ValidUtf8(raw, size)) {
		return JS_ThrowTypeError(ctx, "the data is not valid utf-8");
	}
	const auto text = QString::fromUtf8(raw, int(size)).toUtf8();
	return JS_NewStringLen(ctx, text.constData(), text.size());
}

JSValue RandomFill(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	auto size = std::size_t();
	const auto data = JS_GetUint8Array(ctx, &size, argv[0]);
	if (data && size) {
		base::RandomFill(data, size);
	}
	return JS_UNDEFINED;
}

[[nodiscard]] std::optional<QCryptographicHash::Algorithm> HashAlgorithm(
		JSContext *ctx,
		JSValueConst value) {
	auto size = std::size_t();
	const auto text = JS_ToCStringLen(ctx, &size, value);
	if (!text) {
		return std::nullopt;
	}
	const auto name = std::string_view(text, size);
	const auto result = (name == "sha1")
		? std::make_optional(QCryptographicHash::Sha1)
		: (name == "sha256")
		? std::make_optional(QCryptographicHash::Sha256)
		: (name == "sha384")
		? std::make_optional(QCryptographicHash::Sha384)
		: (name == "sha512")
		? std::make_optional(QCryptographicHash::Sha512)
		: std::nullopt;
	JS_FreeCString(ctx, text);
	return result;
}

[[nodiscard]] QByteArray BytesOf(JSContext *ctx, JSValueConst value) {
	auto size = std::size_t();
	const auto data = JS_GetUint8Array(ctx, &size, value);
	return data
		? QByteArray(reinterpret_cast<const char*>(data), int(size))
		: QByteArray();
}

JSValue Digest(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto algorithm = (argc > 1)
		? HashAlgorithm(ctx, argv[0])
		: std::nullopt;
	if (!algorithm) {
		return JS_ThrowTypeError(
			ctx,
			"the hash is SHA-1, SHA-256, SHA-384 or SHA-512");
	}
	const auto result = QCryptographicHash::hash(
		BytesOf(ctx, argv[1]),
		*algorithm);
	return JS_NewUint8ArrayCopy(
		ctx,
		reinterpret_cast<const uint8_t*>(result.constData()),
		result.size());
}

JSValue Hmac(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto algorithm = (argc > 2)
		? HashAlgorithm(ctx, argv[0])
		: std::nullopt;
	if (!algorithm) {
		return JS_ThrowTypeError(
			ctx,
			"the hash is SHA-1, SHA-256, SHA-384 or SHA-512");
	}
	const auto result = QMessageAuthenticationCode::hash(
		BytesOf(ctx, argv[2]),
		BytesOf(ctx, argv[1]),
		*algorithm);
	return JS_NewUint8ArrayCopy(
		ctx,
		reinterpret_cast<const uint8_t*>(result.constData()),
		result.size());
}

struct Stripped {
	QByteArray code;
	QByteArray map;
};

class Stripper final {
public:
	Stripper();
	~Stripper();

	[[nodiscard]] std::optional<Stripped> strip(
		const QByteArray &code,
		const QString &file,
		crl::time budget,
		QString &error);

private:
	static int Interrupt(JSContext *ctx, void *opaque);

	JSRuntime *_rt = nullptr;
	JSContext *_ctx = nullptr;
	JSValue _function = JS_UNDEFINED;
	crl::time _deadline = 0;
	QString _error;

};

Stripper::Stripper()
: _rt(JS_NewRuntime()) {
	JS_SetMaxStackSize(_rt, kStripStackLimit);
	if constexpr (::Platform::IsMobile()) {
		JS_SetMemoryLimit(_rt, kStripMemoryLimit);
		JS_SetInterruptHandler(_rt, Interrupt, this);
	}
	_ctx = JS_NewContext(_rt);
	auto file = QFile(u":/tele/scripting/strip.js"_q);
	if (!file.open(QIODevice::ReadOnly)) {
		_error = u"the TypeScript stripper is missing"_q;
		return;
	}
	const auto code = file.readAll();
	JS_UpdateStackTop(_rt);
	auto result = JS_Eval(
		_ctx,
		code.constData(),
		code.size(),
		"strip.js",
		JS_EVAL_TYPE_GLOBAL);
	if (JS_IsException(result)) {
		_error = u"the TypeScript stripper failed to start"_q;
		JS_FreeValue(_ctx, JS_GetException(_ctx));
		return;
	}
	JS_FreeValue(_ctx, result);
	auto global = JS_GetGlobalObject(_ctx);
	_function = JS_GetPropertyStr(_ctx, global, "__teleStrip");
	JS_FreeValue(_ctx, global);
	if (!JS_IsFunction(_ctx, _function)) {
		_error = u"the TypeScript stripper is broken"_q;
	}
}

Stripper::~Stripper() {
	JS_FreeValue(_ctx, _function);
	JS_FreeContext(_ctx);
	JS_FreeRuntime(_rt);
}

int Stripper::Interrupt(JSContext *ctx, void *opaque) {
	const auto deadline = static_cast<Stripper*>(opaque)->_deadline;
	return (deadline && crl::now() > deadline) ? 1 : 0;
}

std::optional<Stripped> Stripper::strip(
		const QByteArray &code,
		const QString &file,
		crl::time budget,
		QString &error) {
	if (!_error.isEmpty()) {
		error = _error;
		return std::nullopt;
	}
	JS_UpdateStackTop(_rt);
	const auto name = file.toUtf8();
	JSValue args[] = {
		JS_NewStringLen(_ctx, code.constData(), code.size()),
		JS_NewStringLen(_ctx, name.constData(), name.size()),
	};
	_deadline = crl::now() + budget;
	auto result = JS_Call(_ctx, _function, JS_UNDEFINED, 2, args);
	_deadline = 0;
	JS_FreeValue(_ctx, args[0]);
	JS_FreeValue(_ctx, args[1]);
	if (JS_IsException(result)) {
		auto exception = JS_GetException(_ctx);
		if (JS_IsUncatchableError(exception)) {
			error = u"took too long and was stopped"_q;
			JS_FreeValue(_ctx, exception);
			return std::nullopt;
		}
		auto message = JS_GetPropertyStr(_ctx, exception, "message");
		auto size = std::size_t();
		const auto text = JS_ToCStringLen(_ctx, &size, message);
		error = text
			? QString::fromUtf8(text, int(size))
			: u"can't strip types"_q;
		if (text) {
			JS_FreeCString(_ctx, text);
		}
		JS_FreeValue(_ctx, message);
		JS_FreeValue(_ctx, exception);
		return std::nullopt;
	}
	const auto property = [&](const char *name) {
		auto value = JS_GetPropertyStr(_ctx, result, name);
		auto size = std::size_t();
		const auto text = JS_IsString(value)
			? JS_ToCStringLen(_ctx, &size, value)
			: nullptr;
		auto bytes = text ? QByteArray(text, int(size)) : QByteArray();
		if (text) {
			JS_FreeCString(_ctx, text);
		}
		JS_FreeValue(_ctx, value);
		return bytes;
	};
	auto stripped = Stripped{
		.code = property("code"),
		.map = property("map"),
	};
	JS_FreeValue(_ctx, result);
	return stripped;
}

void PromiseRejected(
		JSContext *ctx,
		JSValueConst promise,
		JSValueConst reason,
		bool handled,
		void *opaque) {
	static_cast<Engine*>(opaque)->rejected(promise, reason, handled);
}

struct NodeBuiltin {
	std::string_view name;
	std::string_view instead;
};

constexpr auto kNodeBuiltins = std::to_array<NodeBuiltin>({
	{ "assert", "" },
	{ "async_hooks", "" },
	{ "buffer", "Uint8Array, TextEncoder, TextDecoder, atob and btoa" },
	{ "child_process", "tg.unsafe.exec" },
	{ "cluster", "" },
	{ "console", "the global console" },
	{ "constants", "" },
	{ "crypto", "the global crypto (getRandomValues, randomUUID, subtle)" },
	{ "dgram", "fetch and WebSocket" },
	{ "diagnostics_channel", "" },
	{ "dns", "fetch and WebSocket" },
	{ "domain", "" },
	{ "events", "EventTarget" },
	{ "fs", "tg.fs (the script's file area)" },
	{ "http", "fetch and WebSocket" },
	{ "http2", "fetch and WebSocket" },
	{ "https", "fetch and WebSocket" },
	{ "inspector", "" },
	{ "module", "" },
	{ "net", "fetch and WebSocket" },
	{ "os", "" },
	{ "path", "URL and string methods" },
	{ "perf_hooks", "" },
	{ "process", "" },
	{ "punycode", "" },
	{ "querystring", "URLSearchParams" },
	{ "readline", "" },
	{ "repl", "" },
	{ "stream", "" },
	{ "string_decoder", "TextDecoder" },
	{ "sys", "" },
	{ "timers", "setTimeout and setInterval" },
	{ "tls", "fetch and WebSocket" },
	{ "trace_events", "" },
	{ "tty", "" },
	{ "url", "the global URL and URLSearchParams" },
	{ "util", "structuredClone, TextEncoder and TextDecoder" },
	{ "v8", "" },
	{ "vm", "" },
	{ "wasi", "" },
	{ "worker_threads", "Worker" },
	{ "zlib", "the global compression (gzip, deflate)" },
});

constexpr auto kOwnSuffixes = std::array<const char*, 5>{
	"",
	".ts",
	".js",
	"/index.ts",
	"/index.js",
};

constexpr auto kPackageSuffixes = std::array<const char*, 8>{
	"",
	".js",
	".mjs",
	".ts",
	".json",
	"/index.js",
	"/index.mjs",
	"/index.ts",
};

constexpr auto kConditions = std::array<const char*, 4>{
	"import",
	"module",
	"browser",
	"default",
};

constexpr auto kCommonPrefix
	= "(function (exports, require, module, __filename, __dirname) {";
constexpr auto kCommonSuffix = "\n})";

[[nodiscard]] bool Inside(const QString &path, const QString &folder) {
	return (path == folder) || path.startsWith(folder + '/');
}

[[nodiscard]] bool InModules(const QString &path) {
	return (path + '/').contains(u"/node_modules/"_q);
}

[[nodiscard]] const NodeBuiltin *FindBuiltin(const QString &name) {
	const auto first = name.section('/', 0, 0).toStdString();
	const auto i = ranges::find(kNodeBuiltins, first, &NodeBuiltin::name);
	return (i != end(kNodeBuiltins)) ? &*i : nullptr;
}

[[nodiscard]] QString BuiltinError(
		const QString &name,
		const NodeBuiltin *builtin) {
	const auto instead = builtin ? builtin->instead : std::string_view();
	return u"'"_q
		+ name
		+ u"' is a node built-in, and tele scripts don't run on node: "_q
		+ (instead.empty()
			? u"tele has no equivalent"_q
			: (u"use "_q
				+ QString::fromUtf8(instead.data(), int(instead.size()))
				+ u" instead"_q));
}

[[nodiscard]] std::optional<QString> FindFile(
		const QString &path,
		std::span<const char* const> suffixes) {
	for (const auto suffix : suffixes) {
		const auto candidate = path + QString::fromLatin1(suffix);
		if (QFileInfo(candidate).isFile()) {
			return candidate;
		}
	}
	return std::nullopt;
}

[[nodiscard]] std::optional<QString> MatchKey(
		const QJsonObject &map,
		const QString &key,
		QString &match) {
	if (!key.contains('*') && map.contains(key)) {
		return key;
	}
	auto result = std::optional<QString>();
	auto longest = -1;
	for (const auto &pattern : map.keys()) {
		const auto star = int(pattern.indexOf('*'));
		if (star < 0 || pattern.indexOf('*', star + 1) >= 0) {
			continue;
		}
		const auto prefix = pattern.left(star);
		const auto suffix = pattern.mid(star + 1);
		if (key.size() < pattern.size()
			|| !key.startsWith(prefix)
			|| !key.endsWith(suffix)) {
			continue;
		} else if (result
			&& (star < longest
				|| (star == longest && pattern.size() <= result->size()))) {
			continue;
		}
		result = pattern;
		longest = star;
		match = key.mid(star, key.size() - star - suffix.size());
	}
	return result;
}

class ModuleResolver final {
public:
	ModuleResolver(
		QString root,
		QString limit,
		std::vector<QString> &files);

	[[nodiscard]] std::optional<QString> resolve(
		const QString &directory,
		const QString &name,
		QString &error);

private:
	[[nodiscard]] std::optional<QString> relative(
		const QString &directory,
		const QString &name,
		QString &error);
	[[nodiscard]] std::optional<QString> package(
		const QString &directory,
		const QString &name,
		QString &error);
	[[nodiscard]] std::optional<QString> internal(
		const QString &directory,
		const QString &name,
		QString &error);
	[[nodiscard]] std::optional<QString> entry(
		const QString &folder,
		const QString &owner,
		const QString &subpath,
		QString &error);
	[[nodiscard]] std::optional<QString> target(
		const QString &folder,
		const QJsonValue &value,
		const QString &match,
		const QString &name,
		bool imports,
		QString &error);
	[[nodiscard]] std::optional<QJsonObject> manifest(
		const QString &folder,
		QString &error);
	[[nodiscard]] QString shown(const QString &path) const;
	void watch(const QString &path);

	const QString _root;
	const QString _limit;
	const QString _modules;
	std::vector<QString> &_files;

};

ModuleResolver::ModuleResolver(
	QString root,
	QString limit,
	std::vector<QString> &files)
: _root(std::move(root))
, _limit(std::move(limit))
, _modules(_limit + u"/node_modules"_q)
, _files(files) {
}

std::optional<QString> ModuleResolver::resolve(
		const QString &directory,
		const QString &name,
		QString &error) {
	if (name == u"."_q
		|| name == u".."_q
		|| name.startsWith(u"./"_q)
		|| name.startsWith(u"../"_q)) {
		return relative(directory, name, error);
	} else if (name.startsWith('#')) {
		return internal(directory, name, error);
	} else if (name.startsWith(u"node:"_q)) {
		error = BuiltinError(name, FindBuiltin(name.mid(5)));
		return std::nullopt;
	} else if (name.isEmpty()
		|| name.startsWith('/')
		|| name.contains(':')
		|| name.contains('\\')) {
		error = u"only relative imports, 'tele' and packages from "
			"node_modules work, not '"_q
			+ name
			+ '\'';
		return std::nullopt;
	}
	return package(directory, name, error);
}

std::optional<QString> ModuleResolver::relative(
		const QString &directory,
		const QString &name,
		QString &error) {
	const auto path = QDir::cleanPath(directory + '/' + name);
	if (!Inside(path, _root) && !Inside(path, _modules)) {
		error = u"'"_q + name + u"' is outside the script"_q;
		return std::nullopt;
	}
	const auto found = InModules(directory)
		? FindFile(path, kPackageSuffixes)
		: FindFile(path, kOwnSuffixes);
	if (!found) {
		error = u"can't find '"_q + name + '\'';
	}
	return found;
}

std::optional<QString> ModuleResolver::package(
		const QString &directory,
		const QString &name,
		QString &error) {
	const auto parts = name.split('/');
	const auto scoped = name.startsWith('@');
	const auto count = scoped ? 2 : 1;
	const auto invalid = (parts.size() < count)
		|| ranges::any_of(parts, [](const QString &part) {
			return part.isEmpty() || part == u"."_q || part == u".."_q;
		});
	if (invalid) {
		error = u"'"_q + name + u"' is not a valid package name"_q;
		return std::nullopt;
	}
	const auto packageName = QStringList(parts.mid(0, count)).join('/');
	const auto subpath = (parts.size() > count)
		? (u"./"_q + QStringList(parts.mid(count)).join('/'))
		: u"."_q;
	auto probed = std::vector<QString>();
	for (auto folder = directory; ; folder = QFileInfo(folder).path()) {
		if (QFileInfo(folder).fileName() != u"node_modules"_q) {
			const auto candidate = folder + u"/node_modules/"_q + packageName;
			if (QFileInfo(candidate).isDir()) {
				return entry(candidate, packageName, subpath, error);
			}
			probed.push_back(candidate);
		}
		if (folder == _limit || !Inside(folder, _limit)) {
			break;
		}
	}
	for (const auto &path : probed) {
		watch(path);
	}
	if (const auto builtin = scoped ? nullptr : FindBuiltin(packageName)) {
		error = BuiltinError(name, builtin);
	} else {
		error = u"can't find package '"_q
			+ packageName
			+ u"' in node_modules: install it in the scripts folder "
			"(npm install "_q
			+ packageName
			+ ')';
	}
	return std::nullopt;
}

std::optional<QString> ModuleResolver::internal(
		const QString &directory,
		const QString &name,
		QString &error) {
	for (auto folder = directory; ; folder = QFileInfo(folder).path()) {
		const auto file = folder + u"/package.json"_q;
		if (QFileInfo(file).isFile()) {
			const auto json = manifest(folder, error);
			if (!json) {
				return std::nullopt;
			}
			const auto imports = json->value(u"imports"_q).toObject();
			auto match = QString();
			const auto key = MatchKey(imports, name, match);
			if (!key) {
				error = u"'"_q
					+ name
					+ u"' is not in the \"imports\" of "_q
					+ shown(file);
				return std::nullopt;
			}
			const auto path = target(
				folder,
				imports.value(*key),
				match,
				name,
				true,
				error);
			if (path && !QFileInfo(*path).isFile()) {
				error = u"can't find '"_q
					+ shown(*path)
					+ u"' that "_q
					+ shown(file)
					+ u" maps '"_q
					+ name
					+ u"' to"_q;
				return std::nullopt;
			}
			return path;
		} else if (folder == _limit || !Inside(folder, _limit)) {
			break;
		}
	}
	error = u"'"_q + name + u"' needs an \"imports\" field in a package.json"_q;
	return std::nullopt;
}

std::optional<QString> ModuleResolver::entry(
		const QString &folder,
		const QString &owner,
		const QString &subpath,
		QString &error) {
	const auto json = manifest(folder, error);
	if (!json) {
		return std::nullopt;
	}
	const auto name = (subpath == u"."_q)
		? owner
		: (owner + subpath.mid(1));
	const auto exports = json->value(u"exports"_q);
	if (!exports.isUndefined() && !exports.isNull()) {
		const auto object = exports.toObject();
		const auto sugar = !exports.isObject()
			|| ranges::none_of(object.keys(), [](const QString &key) {
				return key.startsWith('.');
			});
		auto map = sugar ? QJsonObject() : object;
		if (sugar) {
			map.insert(u"."_q, exports);
		}
		auto match = QString();
		const auto key = MatchKey(map, subpath, match);
		if (!key) {
			error = u"package '"_q
				+ owner
				+ u"' doesn't export '"_q
				+ subpath
				+ '\'';
			return std::nullopt;
		}
		const auto path = target(
			folder,
			map.value(*key),
			match,
			name,
			false,
			error);
		if (path && !QFileInfo(*path).isFile()) {
			error = u"can't find '"_q
				+ shown(*path)
				+ u"' that package '"_q
				+ owner
				+ u"' exports as '"_q
				+ subpath
				+ '\'';
			return std::nullopt;
		}
		return path;
	} else if (subpath == u"."_q) {
		for (const auto &field : { u"module"_q, u"main"_q }) {
			const auto value = json->value(field).toString();
			const auto path = QDir::cleanPath(folder + '/' + value);
			if (value.isEmpty() || !Inside(path, folder)) {
				continue;
			} else if (auto found = FindFile(path, kPackageSuffixes)) {
				return found;
			}
		}
		if (auto found = FindFile(folder + u"/index"_q, kPackageSuffixes)) {
			return found;
		}
		error = u"package '"_q
			+ owner
			+ u"' has no entry file: no exports, module, main or index.js"_q;
		return std::nullopt;
	}
	const auto path = QDir::cleanPath(folder + '/' + subpath.mid(2));
	if (Inside(path, folder)) {
		if (auto found = FindFile(path, kPackageSuffixes)) {
			return found;
		}
	}
	error = u"can't find '"_q + name + '\'';
	return std::nullopt;
}

std::optional<QString> ModuleResolver::target(
		const QString &folder,
		const QJsonValue &value,
		const QString &match,
		const QString &name,
		bool imports,
		QString &error) {
	const auto file = shown(folder + u"/package.json"_q);
	if (value.isString()) {
		auto text = value.toString();
		if (text.startsWith(u"./"_q)) {
			const auto path = QDir::cleanPath(
				folder + '/' + text.mid(2).replace('*', match));
			if (Inside(path, folder)) {
				return path;
			}
		} else if (imports
			&& !text.startsWith('/')
			&& !text.startsWith(u"../"_q)
			&& !text.contains(':')) {
			return package(folder, text.replace('*', match), error);
		}
		error = u"'"_q
			+ name
			+ u"': "_q
			+ file
			+ u" has an invalid target '"_q
			+ value.toString()
			+ '\'';
		return std::nullopt;
	} else if (value.isArray()) {
		const auto array = value.toArray();
		for (auto i = 0; i != int(array.size()); ++i) {
			auto path = target(
				folder,
				array.at(i),
				match,
				name,
				imports,
				error);
			if (path) {
				return path;
			}
		}
		return std::nullopt;
	} else if (value.isObject()) {
		const auto object = value.toObject();
		auto tried = false;
		for (const auto condition : kConditions) {
			const auto key = QString::fromLatin1(condition);
			if (!object.contains(key)) {
				continue;
			}
			tried = true;
			const auto path = target(
				folder,
				object.value(key),
				match,
				name,
				imports,
				error);
			if (path) {
				return path;
			}
		}
		if (!tried) {
			error = u"'"_q
				+ name
				+ u"': "_q
				+ file
				+ u" has no condition tele uses (import, module, browser "
				"or default), only "_q
				+ object.keys().join(u", "_q);
		}
		return std::nullopt;
	}
	error = u"'"_q + name + u"' is not exported by "_q + file;
	return std::nullopt;
}

std::optional<QJsonObject> ModuleResolver::manifest(
		const QString &folder,
		QString &error) {
	const auto path = folder + u"/package.json"_q;
	watch(path);
	auto file = QFile(path);
	if (!file.exists()) {
		return QJsonObject();
	} else if (!file.open(QIODevice::ReadOnly)) {
		error = u"can't read "_q + shown(path);
		return std::nullopt;
	}
	auto failure = QJsonParseError();
	const auto document = QJsonDocument::fromJson(file.readAll(), &failure);
	if (failure.error != QJsonParseError::NoError) {
		error = shown(path) + u" is not valid json: "_q + failure.errorString();
		return std::nullopt;
	} else if (!document.isObject()) {
		error = shown(path) + u" is not a json object"_q;
		return std::nullopt;
	}
	return document.object();
}

QString ModuleResolver::shown(const QString &path) const {
	return Inside(path, _limit) ? QDir(_limit).relativeFilePath(path) : path;
}

void ModuleResolver::watch(const QString &path) {
	if (!ranges::contains(_files, path)) {
		_files.push_back(path);
	}
}

[[nodiscard]] bool CommonJs(const QString &path, const QByteArray &code) {
	if (path.endsWith(u".cjs"_q, Qt::CaseInsensitive)) {
		return true;
	} else if (!InModules(path)
		|| !path.endsWith(u".js"_q, Qt::CaseInsensitive)) {
		return false;
	}
	static const auto esm = QRegularExpression(
		uR"re((?:^|[;}])\s*(?:import\b\s*[\w{*'"]|export\b\s*[\w{*]))re"_q,
		QRegularExpression::MultilineOption);
	static const auto commonjs = QRegularExpression(
		uR"re(\bmodule\.exports\b|\bexports\.[A-Za-z_$][\w$]*\s*=|\brequire\s*\()re"_q);
	const auto text = QString::fromUtf8(code);
	return !esm.match(text).hasMatch() && commonjs.match(text).hasMatch();
}

[[nodiscard]] bool JsonRequested(
		JSContext *ctx,
		const QString &path,
		JSValueConst attributes) {
	if (path.endsWith(u".json"_q, Qt::CaseInsensitive)) {
		return true;
	} else if (!JS_IsObject(attributes)) {
		return false;
	}
	auto type = JS_GetPropertyStr(ctx, attributes, "type");
	const auto text = JS_IsString(type) ? JS_ToCString(ctx, type) : nullptr;
	const auto result = text && !std::strcmp(text, "json");
	if (text) {
		JS_FreeCString(ctx, text);
	}
	JS_FreeValue(ctx, type);
	return result;
}

int InitDefaultExport(JSContext *ctx, JSModuleDef *module) {
	return JS_SetModuleExport(
		ctx,
		module,
		"default",
		JS_GetModulePrivateValue(ctx, module));
}

int InitCommonModule(JSContext *ctx, JSModuleDef *module) {
	auto body = JS_GetModulePrivateValue(ctx, module);
	const auto atom = JS_GetModuleName(ctx, module);
	auto file = JS_AtomToString(ctx, atom);
	JS_FreeAtom(ctx, atom);
	auto global = JS_GetGlobalObject(ctx);
	auto run = JS_GetPropertyStr(ctx, global, "__teleCommonJs");
	JS_FreeValue(ctx, global);
	JSValueConst args[] = { body, file };
	auto exports = JS_Call(ctx, run, JS_UNDEFINED, 2, args);
	JS_FreeValue(ctx, run);
	JS_FreeValue(ctx, file);
	JS_FreeValue(ctx, body);
	if (JS_IsException(exports)) {
		return -1;
	}
	return JS_SetModuleExport(ctx, module, "default", exports);
}

[[nodiscard]] JSModuleDef *ValueModule(
		JSContext *ctx,
		const char *name,
		JSValue value,
		JSModuleInitFunc *init) {
	if (JS_IsException(value)) {
		return nullptr;
	}
	const auto module = JS_NewCModule(ctx, name, init);
	if (!module) {
		JS_FreeValue(ctx, value);
		return nullptr;
	}
	JS_AddModuleExport(ctx, module, "default");
	JS_SetModulePrivateValue(ctx, module, value);
	return module;
}

[[nodiscard]] JSModuleDef *JsonModule(
		JSContext *ctx,
		const char *name,
		const QByteArray &code) {
	return ValueModule(
		ctx,
		name,
		JS_ParseJSON(ctx, code.constData(), code.size(), name),
		InitDefaultExport);
}

[[nodiscard]] JSModuleDef *CommonModule(
		JSContext *ctx,
		const char *name,
		const QByteArray &code) {
	const auto wrapped = QByteArray(kCommonPrefix) + code + kCommonSuffix;
	return ValueModule(
		ctx,
		name,
		JS_Eval(
			ctx,
			wrapped.constData(),
			wrapped.size(),
			name,
			JS_EVAL_TYPE_GLOBAL),
		InitCommonModule);
}

[[nodiscard]] int Base64Digit(char c) {
	return (c >= 'A' && c <= 'Z') ? (c - 'A')
		: (c >= 'a' && c <= 'z') ? (c - 'a' + 26)
		: (c >= '0' && c <= '9') ? (c - '0' + 52)
		: (c == '+') ? 62
		: (c == '/') ? 63
		: -1;
}

[[nodiscard]] QString StrippedFolder() {
	return cWorkingDir() + u"tdata/tele_scripts_code/"_q;
}

[[nodiscard]] QString StrippedPath(const QByteArray &code) {
	static const auto version = [] {
		auto file = QFile(u":/tele/scripting/strip.js"_q);
		return file.open(QIODevice::ReadOnly)
			? QCryptographicHash::hash(
				file.readAll(),
				QCryptographicHash::Sha256)
			: QByteArray();
	}();
	auto hash = QCryptographicHash(QCryptographicHash::Sha256);
	hash.addData(version);
	hash.addData(code);
	return StrippedFolder() + QString::fromLatin1(hash.result().toHex());
}

void SaveStripped(const QString &path, const Stripped &stripped) {
	auto folder = QDir(StrippedFolder());
	if (folder.exists() && folder.count() > kMaxStripped) {
		folder.removeRecursively();
	}
	folder.mkpath(u"."_q);
	auto file = QSaveFile(path);
	if (file.open(QIODevice::WriteOnly)) {
		auto stream = QDataStream(&file);
		stream << stripped.code << stripped.map;
		file.commit();
	}
}

} // namespace

struct StripResult {
	std::optional<Stripped> stripped;
	QString error;
};

class StripWorker final {
public:
	StripWorker();
	~StripWorker();

	[[nodiscard]] static std::shared_ptr<StripWorker> Shared();

	[[nodiscard]] std::optional<Stripped> strip(
		const QByteArray &code,
		const QString &file,
		QString &error,
		crl::time budget = kStripBudget);
	void later(StripRequest request, Fn<void(StripResult)> done);

private:
	[[nodiscard]] Stripper &stripper();

	QThread _thread;
	std::unique_ptr<QObject> _context;
	std::unique_ptr<Stripper> _stripper;

};

StripWorker::StripWorker()
: _context(std::make_unique<QObject>()) {
	_thread.setStackSize(kStripThreadStack);
	_context->moveToThread(&_thread);
	_thread.start();
}

StripWorker::~StripWorker() {
	QMetaObject::invokeMethod(_context.get(), [&] {
		_stripper = nullptr;
	}, Qt::BlockingQueuedConnection);
	_thread.quit();
	_thread.wait();
}

std::shared_ptr<StripWorker> StripWorker::Shared() {
	static auto weak = std::weak_ptr<StripWorker>();
	if (auto result = weak.lock()) {
		return result;
	}
	auto result = std::make_shared<StripWorker>();
	weak = result;
	return result;
}

Stripper &StripWorker::stripper() {
	if (!_stripper) {
		_stripper = std::make_unique<Stripper>();
	}
	return *_stripper;
}

std::optional<Stripped> StripWorker::strip(
		const QByteArray &code,
		const QString &file,
		QString &error,
		crl::time budget) {
	auto result = std::optional<Stripped>();
	QMetaObject::invokeMethod(_context.get(), [&] {
		result = stripper().strip(code, file, budget, error);
	}, Qt::BlockingQueuedConnection);
	return result;
}

void StripWorker::later(
		StripRequest request,
		Fn<void(StripResult)> done) {
	QMetaObject::invokeMethod(_context.get(), [=] {
		auto result = StripResult();
		result.stripped = stripper().strip(
			request.code,
			request.path,
			kStripBudget,
			result.error);
		if (result.stripped) {
			SaveStripped(StrippedPath(request.code), *result.stripped);
		}
		crl::on_main([=, result = std::move(result)]() mutable {
			done(std::move(result));
		});
	}, Qt::QueuedConnection);
}

namespace {

struct StripState {
	std::shared_ptr<StripWorker> worker;
	base::flat_map<QString, StripResult> results;
	int pending = 0;
};

[[nodiscard]] StripState &Strips() {
	static auto result = StripState();
	return result;
}

[[nodiscard]] std::optional<StripResult> FindStripped(
		const QByteArray &code) {
	const auto path = StrippedPath(code);
	const auto &results = Strips().results;
	if (const auto i = results.find(path); i != end(results)) {
		return i->second;
	}
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return std::nullopt;
	}
	auto stripped = Stripped();
	auto stream = QDataStream(&file);
	stream >> stripped.code >> stripped.map;
	if (stream.status() != QDataStream::Ok) {
		return std::nullopt;
	}
	return StripResult{ .stripped = std::move(stripped) };
}

} // namespace

void StripLater(StripRequest request, Fn<void()> done) {
	auto &state = Strips();
	if (!state.worker) {
		state.worker = StripWorker::Shared();
	}
	++state.pending;
	const auto path = StrippedPath(request.code);
	state.worker->later(std::move(request), [=](StripResult result) {
		auto &state = Strips();
		if (!result.stripped || !QFile::exists(path)) {
			state.results.emplace(path, std::move(result));
		}
		if (!--state.pending) {
			state.worker = nullptr;
		}
		done();
	});
}

Engine *EngineOf(JSContext *ctx) {
	return static_cast<Engine*>(JS_GetContextOpaque(ctx));
}

Engine::Engine(
	QString entry,
	QString root,
	Fn<void(LogLevel, QString, QByteArray)> log,
	EngineKind kind)
: _entry(QDir::cleanPath(entry))
, _root(QDir::cleanPath(root))
, _log(std::move(log))
, _kind(kind)
, _rt(JS_NewRuntime()) {
	JS_SetRuntimeOpaque(_rt, this);
	JS_SetMemoryLimit(_rt, kMemoryLimit);
	JS_SetMaxStackSize(_rt, kStackLimit);
	JS_SetInterruptHandler(_rt, Interrupt, this);
	JS_SetModuleLoaderFunc2(_rt, Normalize, Load, CheckAttributes, this);
	JS_SetHostPromiseRejectionTracker(_rt, PromiseRejected, this);
	_ctx = JS_NewContext(_rt);
	JS_SetContextOpaque(_ctx, this);
	installGlobals();
}

Engine::Engine(
	not_null<Engine*> parent,
	Fn<void(LogLevel, QString, QByteArray)> log)
: _entry(parent->_entry)
, _root(parent->_root)
, _log(std::move(log))
, _kind(EngineKind::Script)
, _parent(parent->_parent ? parent->_parent : parent.get())
, _rt(parent->_rt) {
	_ctx = JS_NewContext(_rt);
	JS_AddIntrinsicDOMException(_ctx);
	JS_SetContextOpaque(_ctx, this);
	_parent->unbudgeted([=] { installGlobals(); });
}

Engine::~Engine() {
	auto timers = base::take(_timers);
	for (auto &[id, timer] : timers) {
		timer.timer = nullptr;
		JS_FreeValue(_ctx, timer.function);
	}
	for (auto &[promise, reason] : base::take(_rejected)) {
		JS_FreeValue(_ctx, promise);
		JS_FreeValue(_ctx, reason);
	}
	JS_SetContextOpaque(_ctx, nullptr);
	JS_FreeContext(_ctx);
	if (!_parent) {
		JS_FreeRuntime(_rt);
	}
}

void Engine::unbudgeted(Fn<void()> callback) {
	if (_parent) {
		_parent->unbudgeted(std::move(callback));
		return;
	}
	const auto started = crl::now();
	const auto deadline = std::exchange(_deadline, 0);
	callback();
	if (deadline && _depth) {
		_deadline = deadline + (crl::now() - started);
	}
}

JSContext *Engine::ctx() const {
	return _ctx;
}

void Engine::setOwner(void *owner) {
	_owner = owner;
}

void *Engine::owner() const {
	return _owner;
}

const QString &Engine::root() const {
	return _root;
}

const QString &Engine::entry() const {
	return _entry;
}

void Engine::interrupt() {
	if (_parent) {
		_parent->interrupt();
		return;
	}
	_interrupted = true;
	WakeInterrupted();
}

bool Engine::interrupted() const {
	return _parent ? _parent->interrupted() : _interrupted.load();
}

void Engine::setGuardKey(uint64 key) {
	_guardKey = key;
}

void Engine::limitStart(crl::time allowance) {
	_allowance = allowance;
}

void Engine::finishStart() {
	_allowance = std::nullopt;
	_busyFrom = 0;
}

void Engine::setOverloadHandler(Fn<void()> handler) {
	_overload = std::move(handler);
}

void Engine::setPausedCheck(Fn<bool()> paused) {
	_paused = std::move(paused);
}

void Engine::resume() {
	for (const auto id : base::take(_overdue)) {
		const auto i = _timers.find(id);
		if (i != end(_timers)) {
			i->second.timer->callOnce(0);
		}
	}
}

void Engine::noteBusy(crl::time duration) {
	const auto now = crl::now();
	if (now - _busyFrom > kOverloadWindow) {
		_busyFrom = now;
		_busy = 0;
		_overruns = 0;
	}
	_busy += duration;
	checkOverload();
}

bool Engine::overran() const {
	return (_overruns > 0);
}

void Engine::noteOverrun() {
	if (_parent) {
		_parent->noteOverrun();
		return;
	}
	++_overruns;
	NoteScriptOverrun();
	checkOverload();
}

void Engine::checkOverload() {
	if (_busy < kOverloadBusy && _overruns < kOverloadOverruns) {
		return;
	} else if (const auto handler = base::take(_overload)) {
		handler();
	}
}

void Engine::setFaultHandler(Fn<void(JSValueConst)> handler) {
	_fault = std::move(handler);
}

QString Engine::lastError() const {
	return _lastError;
}

int Engine::errors() const {
	return _errors;
}

const std::vector<QString> &Engine::files() const {
	return _files;
}

void Engine::log(LogLevel level, QString text, QByteArray values) {
	if (_log) {
		_log(level, std::move(text), std::move(values));
	}
}

int Engine::Interrupt(JSContext *ctx, void *opaque) {
	const auto engine = static_cast<Engine*>(opaque);
	if (engine->_kind == EngineKind::Worker) {
		WaitWhilePaused(engine->_interrupted);
	}
	return (engine->_interrupted
		|| (engine->_deadline && crl::now() > engine->_deadline)) ? 1 : 0;
}

void Engine::enter(crl::time budget) {
	if (_parent) {
		_parent->enter(budget);
		return;
	} else if (!_depth++) {
		if (_kind == EngineKind::Worker) {
			WaitWhilePaused(_interrupted);
		}
		_enteredAt = crl::now();
		JS_UpdateStackTop(_rt);
		if (_kind == EngineKind::Script) {
			_guardOuter = EnterGuardedScript(_guardKey);
			if (_allowance) {
				budget = std::min(budget, std::max(*_allowance, crl::time(1)));
			}
		}
		_deadline = (budget && _kind == EngineKind::Script)
			? (crl::now() + budget)
			: 0;
	}
}

void Engine::leave() {
	if (_parent) {
		_parent->leave();
		return;
	} else if (!--_depth) {
		_deadline = 0;
		const auto spent = crl::now() - _enteredAt;
		if (_kind == EngineKind::Script) {
			LeaveGuardedScript(_guardOuter);
			NoteScriptTime(spent);
			if (_allowance) {
				*_allowance -= spent;
			}
		}
		noteBusy(spent);
	}
}

constexpr auto kExtensionsRegistry = "Object.defineProperty(globalThis, "
	"'__teleExtensions', { value: [] });";

void Engine::installGlobals() {
	auto scope = JS_GetGlobalObject(_ctx);
	JS_DefinePropertyValueStr(
		_ctx,
		scope,
		"__teleSourceColumn",
		JS_NewCFunction(_ctx, MapColumn, "__teleSourceColumn", 3),
		0);
	JS_FreeValue(_ctx, scope);
	auto prelude = JS_Eval(
		_ctx,
		kPrelude,
		std::strlen(kPrelude),
		"<tele>",
		JS_EVAL_TYPE_GLOBAL);
	JS_FreeValue(_ctx, prelude);
	const auto evaluate = [&](const QString &path, const char *name) {
		auto file = QFile(path);
		if (!file.open(QIODevice::ReadOnly)) {
			return;
		}
		const auto code = file.readAll();
		auto value = JS_Eval(
			_ctx,
			code.constData(),
			code.size(),
			name,
			JS_EVAL_TYPE_GLOBAL);
		if (JS_IsException(value)) {
			report(QString::fromUtf8(name));
		}
		JS_FreeValue(_ctx, value);
	};
	auto registry = JS_Eval(
		_ctx,
		kExtensionsRegistry,
		std::strlen(kExtensionsRegistry),
		"<tele extensions>",
		JS_EVAL_TYPE_GLOBAL);
	JS_FreeValue(_ctx, registry);
	const auto worker = (_kind == EngineKind::Worker);
	for (const auto &path : worker ? WorkerScripts() : ExtensionScripts()) {
		const auto name = (u"<tele "_q + path.section('/', -1) + '>').toUtf8();
		evaluate(path, name.constData());
	}
	auto file = QFile(u":/tele/scripting/runtime.js"_q);
	if (!worker && file.open(QIODevice::ReadOnly)) {
		const auto code = file.readAll();
		auto runtime = JS_Eval(
			_ctx,
			code.constData(),
			code.size(),
			"<tele runtime>",
			JS_EVAL_TYPE_GLOBAL);
		if (JS_IsException(runtime)) {
			report(u"the runtime"_q);
		}
		JS_FreeValue(_ctx, runtime);
	}

	auto global = JS_GetGlobalObject(_ctx);
	auto console = JS_NewObject(_ctx);
	const auto level = [&](const char *name, LogLevel value) {
		JS_SetPropertyStr(
			_ctx,
			console,
			name,
			JS_NewCFunctionMagic(
				_ctx,
				Console,
				name,
				1,
				JS_CFUNC_generic_magic,
				int(value)));
	};
	level("log", LogLevel::Info);
	level("info", LogLevel::Info);
	level("debug", LogLevel::Info);
	level("warn", LogLevel::Warning);
	level("error", LogLevel::Error);
	JS_SetPropertyStr(_ctx, global, "console", console);
	JS_SetPropertyStr(
		_ctx,
		global,
		"setTimeout",
		JS_NewCFunctionMagic(
			_ctx,
			SetTimer,
			"setTimeout",
			2,
			JS_CFUNC_generic_magic,
			0));
	JS_SetPropertyStr(
		_ctx,
		global,
		"setInterval",
		JS_NewCFunctionMagic(
			_ctx,
			SetTimer,
			"setInterval",
			2,
			JS_CFUNC_generic_magic,
			1));
	JS_SetPropertyStr(
		_ctx,
		global,
		"clearTimeout",
		JS_NewCFunction(_ctx, ClearTimer, "clearTimeout", 1));
	JS_SetPropertyStr(
		_ctx,
		global,
		"clearInterval",
		JS_NewCFunction(_ctx, ClearTimer, "clearInterval", 1));
	if (!worker) {
		JS_SetPropertyStr(
			_ctx,
			global,
			"defineScript",
			JS_NewCFunction(_ctx, DefineScript, "defineScript", 1));
	}
	JS_SetPropertyStr(
		_ctx,
		global,
		"__teleUtf8Encode",
		JS_NewCFunction(_ctx, Utf8Encode, "__teleUtf8Encode", 1));
	JS_SetPropertyStr(
		_ctx,
		global,
		"__teleUtf8Decode",
		JS_NewCFunction(_ctx, Utf8Decode, "__teleUtf8Decode", 2));
	JS_SetPropertyStr(
		_ctx,
		global,
		"__teleRandomFill",
		JS_NewCFunction(_ctx, RandomFill, "__teleRandomFill", 1));
	JS_SetPropertyStr(
		_ctx,
		global,
		"__teleDigest",
		JS_NewCFunction(_ctx, Digest, "__teleDigest", 2));
	JS_SetPropertyStr(
		_ctx,
		global,
		"__teleHmac",
		JS_NewCFunction(_ctx, Hmac, "__teleHmac", 3));
	JS_FreeValue(_ctx, global);
}

QString Engine::stringify(JSValueConst value) {
	auto global = JS_GetGlobalObject(_ctx);
	auto format = JS_GetPropertyStr(_ctx, global, "__teleFormat");
	JS_FreeValue(_ctx, global);
	auto result = JS_Call(
		_ctx,
		format,
		JS_UNDEFINED,
		1,
		const_cast<JSValue*>(&value));
	JS_FreeValue(_ctx, format);
	if (JS_IsException(result)) {
		JS_FreeValue(_ctx, JS_GetException(_ctx));
		return u"[unprintable]"_q;
	}
	auto size = std::size_t();
	const auto text = JS_ToCStringLen(_ctx, &size, result);
	auto string = text ? LogText(text, size) : QString();
	if (text) {
		JS_FreeCString(_ctx, text);
	}
	JS_FreeValue(_ctx, result);
	return string;
}

QString Engine::describe(JSValueConst error) {
	if (JS_IsUncatchableError(error)) {
		return u"took too long and was stopped"_q;
	}
	return stringify(error);
}

void Engine::report(const QString &where) {
	++_errors;
	auto exception = JS_GetException(_ctx);
	_lastError = describe(exception);
	if (JS_IsUncatchableError(exception)) {
		noteOverrun();
	}
	if (_fault) {
		_fault(exception);
	} else {
		log(LogLevel::Fault, where + u": "_q + _lastError);
	}
	JS_FreeValue(_ctx, exception);
}

JSValue Engine::call(
		JSValueConst function,
		JSValueConst self,
		std::span<JSValueConst> args,
		crl::time budget,
		const QString &where) {
	if (const auto root = _parent ? _parent : this; !root->_depth) {
		root->_timedTail = QString();
	}
	enter(budget);
	auto result = JS_Call(
		_ctx,
		function,
		self,
		int(args.size()),
		const_cast<JSValue*>(args.data()));
	leave();
	if (JS_IsException(result)) {
		report(where);
		return JS_UNDEFINED;
	}
	return result;
}

JSValue Engine::timedCall(
		JSValueConst function,
		JSValueConst self,
		std::span<JSValueConst> args,
		crl::time budget,
		const QString &where) {
	const auto root = _parent ? _parent : this;
	if (root->_depth) {
		return call(function, self, args, budget, where);
	}
	const auto started = crl::profile();
	auto result = call(function, self, args, budget, where);
	root->record(where, crl::profile() - started);
	return result;
}

const HookTimings &Engine::timings() const {
	return _parent ? _parent->_timings : _timings;
}

void Engine::record(const QString &where, crl::profile_time duration) {
	auto i = _timings.hooks.find(where);
	if (i == end(_timings.hooks)) {
		if (_timings.hooks.size() >= kMaxTimedHooks) {
			return;
		}
		i = _timings.hooks.emplace(where, HookTiming()).first;
	}
	auto &timing = i->second;
	++timing.calls;
	timing.total += duration;
	timing.max = std::max(timing.max, duration);
	noteSlow(where, duration);
	_timedTail = where;
	_timedTailCall = duration;
}

void Engine::extend(const QString &where, crl::profile_time extra) {
	const auto i = _timings.hooks.find(where);
	if (i == end(_timings.hooks)) {
		return;
	}
	const auto whole = _timedTailCall + extra;
	i->second.total += extra;
	i->second.max = std::max(i->second.max, whole);
	noteSlow(where, whole);
}

void Engine::noteSlow(const QString &where, crl::profile_time duration) {
	if (duration >= kSlowCall) {
		_timings.slowName = where;
		_timings.slowDuration = duration;
		_timings.slowAt = QDateTime::currentSecsSinceEpoch();
	}
}

void Engine::drain(bool flush) {
	if (_parent) {
		_parent->drain(flush);
		return;
	}
	const auto tail = _depth ? QString() : base::take(_timedTail);
	const auto started = tail.isEmpty() ? crl::profile_time() : crl::profile();
	enter(kDrainBudget);
	const auto bounded = (_kind == EngineKind::Script);
	auto i = 0;
	for (; i != kMaxJobs; i += bounded ? 1 : 0) {
		if (_interrupted) {
			break;
		} else if (_deadline && crl::now() > _deadline) {
			log(LogLevel::Fault, u"promise jobs took too long"_q);
			noteOverrun();
			break;
		}
		auto ctx = (JSContext*)nullptr;
		const auto result = JS_ExecutePendingJob(_rt, &ctx);
		if (!result) {
			break;
		} else if (result < 0) {
			report(u"async code"_q);
		}
	}
	if (i == kMaxJobs) {
		noteOverrun();
	}
	leave();
	if (flush) {
		flushRejections();
	}
	if (!tail.isEmpty()) {
		extend(tail, crl::profile() - started);
	}
}

void Engine::rejected(JSValueConst promise, JSValueConst reason, bool handled) {
	if (_parent) {
		_parent->rejected(promise, reason, handled);
		return;
	} else if (!handled) {
		_rejected.emplace_back(
			JS_DupValue(_ctx, promise),
			JS_DupValue(_ctx, reason));
		return;
	}
	const auto i = ranges::find_if(_rejected, [&](const auto &pair) {
		return JS_VALUE_GET_PTR(pair.first) == JS_VALUE_GET_PTR(promise);
	});
	if (i != end(_rejected)) {
		JS_FreeValue(_ctx, i->first);
		JS_FreeValue(_ctx, i->second);
		_rejected.erase(i);
	}
}

void Engine::flushRejections() {
	if (_parent) {
		_parent->flushRejections();
		return;
	}
	for (auto &[promise, reason] : base::take(_rejected)) {
		log(
			LogLevel::Fault,
			u"unhandled promise rejection: "_q + describe(reason));
		JS_FreeValue(_ctx, promise);
		JS_FreeValue(_ctx, reason);
	}
}

std::optional<QString> Engine::resolve(
		const QString &base,
		const QString &name) {
	if (_kind == EngineKind::Worker) {
		_lastError = u"a worker can't import modules, bundle '"_q
			+ name
			+ u"' into the worker file or send its data with postMessage"_q;
		return std::nullopt;
	} else if (name == u"tele"_q) {
		return name;
	}
	const auto directory = QDir::isRelativePath(base)
		? _root
		: QFileInfo(base).absolutePath();
	return ModuleResolver(_root, modulesLimit(), _files).resolve(
		directory,
		name,
		_lastError);
}

QString Engine::modulesLimit() const {
	const auto folder = QDir(ScriptsFolder()).absolutePath();
	return Inside(_root, folder) ? folder : _root;
}

std::optional<QByteArray> Engine::strip(
		const QByteArray &code,
		const QString &path) {
	auto result = FindStripped(code);
	if (!result && _resolving) {
		_waiting = StripRequest{ .path = path, .code = code };
		_lastError = u"waiting"_q;
		return std::nullopt;
	} else if (!result) {
		result.emplace();
		unbudgeted([&] {
			result->stripped = StripWorker::Shared()->strip(
				code,
				path,
				result->error,
				kStripNowBudget);
		});
	}
	if (!result->stripped) {
		_lastError = QFileInfo(path).fileName() + u": "_q + result->error;
		return std::nullopt;
	}
	_sourceLines[path] = ParseSourceMap(
		result->stripped->code,
		result->stripped->map);
	return std::move(result->stripped->code);
}

const std::optional<StripRequest> &Engine::waiting() const {
	return _waiting;
}

std::optional<QByteArray> Engine::transpile(
		const QByteArray &code,
		QString &error) {
	if (!_stripper) {
		_stripper = StripWorker::Shared();
	}
	auto result = _stripper->strip(code, _root + u"/<repl>.ts"_q, error);
	if (!result) {
		return std::nullopt;
	}
	return std::move(result->code);
}

JSValue Engine::evaluate(const QByteArray &code, crl::time budget) {
	enter(budget);
	auto result = JS_Eval(
		_ctx,
		code.constData(),
		code.size(),
		"<repl>",
		JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_ASYNC);
	leave();
	return result;
}

std::optional<QByteArray> Engine::source(const QString &path) {
	if (!ranges::contains(_files, path)) {
		_files.push_back(path);
	}
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		_lastError = u"can't read "_q + path;
		return std::nullopt;
	}
	if (::Platform::IsMobile() && file.size() > kMaxSourceSize) {
		_lastError = path + u" is over %1 MB"_q.arg(
			kMaxSourceSize / (1024 * 1024));
		return std::nullopt;
	}
	const auto code = file.readAll();
	if (!path.endsWith(u".ts"_q, Qt::CaseInsensitive)
		&& !path.endsWith(u".mts"_q, Qt::CaseInsensitive)) {
		return code;
	} else if (::Platform::IsMobile() && _kind == EngineKind::Script) {
		return strip(code, path);
	}
	if (!_stripper) {
		_stripper = StripWorker::Shared();
	}
	auto error = QString();
	auto result = _stripper->strip(code, path, error);
	if (!result) {
		_lastError = QFileInfo(path).fileName() + u": "_q + error;
		return std::nullopt;
	}
	_sourceLines[path] = ParseSourceMap(result->code, result->map);
	return std::move(result->code);
}

Engine::SourceLines Engine::ParseSourceMap(
		const QByteArray &code,
		const QByteArray &map) {
	auto result = SourceLines();
	auto segments = std::vector<SourceSegment>();
	auto fields = std::array<int, 5>();
	auto field = 0;
	auto value = 0;
	auto shift = 0;
	auto generated = 0;
	auto originalLine = 0;
	auto originalColumn = 0;
	auto start = 0;
	const auto segment = [&] {
		if (field > 0) {
			generated += fields[0];
		}
		if (field > 3) {
			originalLine += fields[2];
			originalColumn += fields[3];
			if (originalLine == int(result.size())) {
				segments.push_back({
					.generated = generated,
					.original = originalColumn,
				});
			}
		}
		field = 0;
	};
	const auto line = [&] {
		segment();
		const auto newline = int(code.indexOf('\n', start));
		const auto till = (newline < 0) ? int(code.size()) : newline;
		ranges::sort(segments, ranges::less(), &SourceSegment::generated);
		auto units = 0;
		auto bytes = start;
		for (auto &entry : segments) {
			while (units < entry.generated && bytes < till) {
				const auto c = static_cast<unsigned char>(code[bytes]);
				const auto length = (c < 0xC0) ? 1
					: (c < 0xE0) ? 2
					: (c < 0xF0) ? 3
					: 4;
				units += (length == 4) ? 2 : 1;
				bytes += length;
			}
			entry.generated = bytes - start;
		}
		result.push_back(base::take(segments));
		generated = 0;
		start = (newline < 0) ? int(code.size()) : (newline + 1);
	};
	for (const auto c : map) {
		if (c == ',') {
			segment();
			continue;
		} else if (c == ';') {
			line();
			continue;
		}
		const auto digit = Base64Digit(c);
		if (digit < 0 || shift > 25) {
			return SourceLines();
		}
		value += (digit & 31) << shift;
		if (digit & 32) {
			shift += 5;
			continue;
		}
		if (field < int(fields.size())) {
			fields[field++] = (value & 1) ? -(value >> 1) : (value >> 1);
		}
		value = 0;
		shift = 0;
	}
	line();
	return result;
}

JSValue Engine::MapColumn(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto engine = EngineOf(ctx);
	if (argc < 3 || !engine || !JS_IsString(argv[0])) {
		return (argc > 2) ? JS_DupValue(ctx, argv[2]) : JS_UNDEFINED;
	}
	auto line = int32_t();
	auto column = int32_t();
	if (JS_ToInt32(ctx, &line, argv[1]) < 0
		|| JS_ToInt32(ctx, &column, argv[2]) < 0) {
		return JS_EXCEPTION;
	}
	auto size = std::size_t();
	const auto text = JS_ToCStringLen(ctx, &size, argv[0]);
	if (!text) {
		return JS_EXCEPTION;
	}
	const auto file = QString::fromUtf8(text, int(size));
	JS_FreeCString(ctx, text);
	const auto i = engine->_sourceLines.find(file);
	if (i == end(engine->_sourceLines)
		|| line < 1
		|| column < 1
		|| line > int(i->second.size())) {
		return JS_NewInt32(ctx, column);
	}
	const auto &segments = i->second[line - 1];
	const auto offset = column - 1;
	const auto j = std::upper_bound(
		begin(segments),
		end(segments),
		offset,
		[](int value, const SourceSegment &segment) {
			return value < segment.generated;
		});
	if (j == begin(segments)) {
		return JS_NewInt32(ctx, column);
	}
	const auto &found = *(j - 1);
	return JS_NewInt32(ctx, found.original + (offset - found.generated) + 1);
}

int Engine::CheckAttributes(
		JSContext *ctx,
		void *opaque,
		JSValueConst attributes) {
	if (!JS_IsObject(attributes)) {
		return 0;
	}
	auto properties = (JSPropertyEnum*)nullptr;
	auto count = uint32_t();
	if (JS_GetOwnPropertyNames(
			ctx,
			&properties,
			&count,
			attributes,
			JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
		return -1;
	}
	auto result = 0;
	for (auto i = uint32_t(); i != count && !result; ++i) {
		const auto key = JS_AtomToCString(ctx, properties[i].atom);
		auto value = JS_GetProperty(ctx, attributes, properties[i].atom);
		const auto text = JS_IsString(value)
			? JS_ToCString(ctx, value)
			: nullptr;
		if (!key || std::strcmp(key, "type")) {
			JS_ThrowTypeError(
				ctx,
				"the import attribute '%s' isn't supported, only type: 'json'",
				key ? key : "?");
			result = -1;
		} else if (!text || std::strcmp(text, "json")) {
			JS_ThrowTypeError(
				ctx,
				"import type '%s' isn't supported, only type: 'json'",
				text ? text : "?");
			result = -1;
		}
		if (text) {
			JS_FreeCString(ctx, text);
		}
		if (key) {
			JS_FreeCString(ctx, key);
		}
		JS_FreeValue(ctx, value);
	}
	JS_FreePropertyEnum(ctx, properties, count);
	return result;
}

char *Engine::Normalize(
		JSContext *ctx,
		const char *base,
		const char *name,
		void *opaque) {
	const auto engine = static_cast<Engine*>(opaque);
	const auto result = engine->resolve(
		QString::fromUtf8(base),
		QString::fromUtf8(name));
	if (!result) {
		JS_ThrowReferenceError(
			ctx,
			"%s",
			engine->_lastError.toUtf8().constData());
		return nullptr;
	}
	return js_strdup(ctx, result->toUtf8().constData());
}

int Engine::InitTeleModule(JSContext *ctx, JSModuleDef *module) {
	auto global = JS_GetGlobalObject(ctx);
	for (const auto &[name, hidden] : kModuleExports) {
		if (JS_SetModuleExport(
				ctx,
				module,
				name,
				JS_GetPropertyStr(ctx, global, hidden)) < 0) {
			JS_FreeValue(ctx, global);
			return -1;
		}
	}
	JS_FreeValue(ctx, global);
	return JS_SetModuleExport(
		ctx,
		module,
		"defineScript",
		JS_NewCFunction(ctx, DefineScript, "defineScript", 1));
}

JSModuleDef *Engine::Load(
		JSContext *ctx,
		const char *name,
		void *opaque,
		JSValueConst attributes) {
	const auto engine = static_cast<Engine*>(opaque);
	if (!std::strcmp(name, "tele")) {
		const auto module = JS_NewCModule(ctx, "tele", InitTeleModule);
		if (module) {
			JS_AddModuleExport(ctx, module, "defineScript");
			for (const auto &[name, hidden] : kModuleExports) {
				JS_AddModuleExport(ctx, module, name);
			}
		}
		return module;
	}
	const auto path = QString::fromUtf8(name);
	const auto code = engine->source(path);
	if (!code) {
		JS_ThrowSyntaxError(
			ctx,
			"%s",
			engine->_lastError.toUtf8().constData());
		return nullptr;
	} else if (JsonRequested(ctx, path, attributes)) {
		return JsonModule(ctx, name, *code);
	} else if (CommonJs(path, *code)) {
		return CommonModule(ctx, name, *code);
	}
	auto compiled = JS_Eval(
		ctx,
		code->constData(),
		code->size(),
		name,
		JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
	if (JS_IsException(compiled)) {
		return nullptr;
	}
	const auto module = static_cast<JSModuleDef*>(
		JS_VALUE_GET_PTR(compiled));
	JS_FreeValue(ctx, compiled);
	return module;
}

JSValue Engine::load(QString &error) {
	_resolving = true;
	const auto resolved = gsl::finally([&] { _resolving = false; });
	const auto code = source(_entry);
	if (!code) {
		error = _lastError;
		return JS_UNDEFINED;
	}
	const auto name = _entry.toUtf8();
	enter(kLoadBudget);
	auto compiled = JS_Eval(
		_ctx,
		code->constData(),
		code->size(),
		name.constData(),
		JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
	if (JS_IsException(compiled)) {
		leave();
		report(u"loading"_q);
		error = _lastError;
		return JS_UNDEFINED;
	}
	const auto module = static_cast<JSModuleDef*>(
		JS_VALUE_GET_PTR(compiled));
	if (JS_ResolveModule(_ctx, compiled) < 0) {
		JS_FreeValue(_ctx, compiled);
		leave();
		if (_waiting) {
			JS_FreeValue(_ctx, JS_GetException(_ctx));
			error = _lastError;
			return JS_UNDEFINED;
		}
		report(u"loading"_q);
		error = _lastError;
		return JS_UNDEFINED;
	}
	_resolving = false;
	auto promise = JS_EvalFunction(_ctx, compiled);
	leave();
	if (JS_IsException(promise)) {
		report(u"running"_q);
		error = _lastError;
		return JS_UNDEFINED;
	}
	drain();
	if (JS_IsPromise(promise)) {
		const auto state = JS_PromiseState(_ctx, promise);
		if (state == JS_PROMISE_REJECTED) {
			auto reason = JS_PromiseResult(_ctx, promise);
			_lastError = describe(reason);
			JS_FreeValue(_ctx, reason);
			JS_FreeValue(_ctx, promise);
			error = _lastError;
			return JS_UNDEFINED;
		} else if (state == JS_PROMISE_PENDING) {
			JS_FreeValue(_ctx, promise);
			error = u"top-level await never finished"_q;
			return JS_UNDEFINED;
		}
	}
	JS_FreeValue(_ctx, promise);
	auto space = JS_GetModuleNamespace(_ctx, module);
	auto result = JS_GetPropertyStr(_ctx, space, "default");
	JS_FreeValue(_ctx, space);
	return result;
}

JSValue Engine::Console(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto engine = EngineOf(ctx);
	if (!engine) {
		return JS_UNDEFINED;
	}
	auto global = JS_GetGlobalObject(ctx);
	auto format = JS_GetPropertyStr(ctx, global, "__teleFormat");
	JS_FreeValue(ctx, global);
	auto result = JS_Call(ctx, format, JS_UNDEFINED, argc, argv);
	JS_FreeValue(ctx, format);
	if (JS_IsException(result)) {
		return result;
	}
	auto size = std::size_t();
	const auto text = JS_ToCStringLen(ctx, &size, result);
	auto line = text ? LogText(text, size) : QString();
	if (text) {
		JS_FreeCString(ctx, text);
	}
	JS_FreeValue(ctx, result);
	auto values = QByteArray();
	const auto structured = ranges::any_of(
		std::span<JSValueConst>(argv, argc),
		[](JSValueConst value) { return JS_IsObject(value); });
	if (structured) {
		auto global = JS_GetGlobalObject(ctx);
		auto function = JS_GetPropertyStr(ctx, global, "__teleValues");
		JS_FreeValue(ctx, global);
		auto json = JS_Call(ctx, function, JS_UNDEFINED, argc, argv);
		JS_FreeValue(ctx, function);
		if (JS_IsException(json)) {
			JS_FreeValue(ctx, JS_GetException(ctx));
		} else if (const auto data = JS_ToCStringLen(ctx, &size, json)) {
			if (size <= kMaxLogValues) {
				values = QByteArray(data, int(size));
			}
			JS_FreeCString(ctx, data);
		}
		JS_FreeValue(ctx, json);
	}
	engine->log(LogLevel(magic), std::move(line), std::move(values));
	return JS_UNDEFINED;
}

JSValue Engine::SetTimer(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
		return JS_ThrowTypeError(ctx, "a timer needs a function");
	}
	auto delay = 0.;
	if (argc > 1 && JS_ToFloat64(ctx, &delay, argv[1]) < 0) {
		return JS_EXCEPTION;
	}
	const auto engine = EngineOf(ctx);
	if (!engine) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	const auto repeat = (magic == 1);
	const auto id = ++engine->_timerId;
	auto &timer = engine->_timers[id];
	timer.function = JS_DupValue(ctx, argv[0]);
	timer.repeat = repeat;
	timer.timer = std::make_unique<base::Timer>([=] { engine->fire(id); });
	const auto ms = std::max(
		crl::time(delay > 0 ? delay : 0),
		repeat ? kMinInterval : crl::time(0));
	timer.period = ms;
	if (repeat) {
		timer.timer->callEach(ms);
	} else {
		timer.timer->callOnce(ms);
	}
	return JS_NewInt32(ctx, id);
}

JSValue Engine::ClearTimer(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	auto id = 0;
	if (argc < 1 || JS_ToInt32(ctx, &id, argv[0]) < 0) {
		return JS_UNDEFINED;
	}
	const auto engine = EngineOf(ctx);
	if (!engine) {
		return JS_UNDEFINED;
	}
	const auto i = engine->_timers.find(id);
	if (i != end(engine->_timers)) {
		auto function = i->second.function;
		engine->_timers.erase(i);
		JS_FreeValue(ctx, function);
	}
	return JS_UNDEFINED;
}

void Engine::fire(int id) {
	const auto i = _timers.find(id);
	if (i == end(_timers)) {
		return;
	} else if (_paused && _paused()) {
		i->second.timer->cancel();
		_overdue.push_back(id);
		return;
	} else if (const auto wait = ScriptTimeWait()) {
		i->second.timer->callOnce(wait);
		return;
	} else if (i->second.repeat && !i->second.timer->isActive()) {
		i->second.timer->callEach(i->second.period);
	}
	auto function = JS_DupValue(_ctx, i->second.function);
	if (!i->second.repeat) {
		auto released = i->second.function;
		_timers.erase(i);
		JS_FreeValue(_ctx, released);
	}
	auto result = timedCall(
		function,
		JS_UNDEFINED,
		{},
		kTimerBudget,
		u"a timer"_q);
	JS_FreeValue(_ctx, result);
	JS_FreeValue(_ctx, function);
	drain();
}

JSValue Engine::DefineScript(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	if (argc < 1 || !JS_IsObject(argv[0])) {
		return JS_ThrowTypeError(ctx, "defineScript needs an object");
	}
	auto setup = JS_GetPropertyStr(ctx, argv[0], "setup");
	const auto callable = JS_IsFunction(ctx, setup);
	JS_FreeValue(ctx, setup);
	if (!callable) {
		return JS_ThrowTypeError(ctx, "defineScript needs a setup function");
	}
	auto name = JS_GetPropertyStr(ctx, argv[0], "name");
	const auto named = JS_IsString(name)
		|| (JS_IsObject(name)
			&& !JS_IsArray(name)
			&& !JS_IsFunction(ctx, name));
	JS_FreeValue(ctx, name);
	if (!named) {
		return JS_ThrowTypeError(ctx, "defineScript needs a name");
	}
	return JS_DupValue(ctx, argv[0]);
}

} // namespace Tele::Scripting
