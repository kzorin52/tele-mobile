(() => {
	const define = (name, value) => Object.defineProperty(globalThis, name, {
		value,
		writable: true,
		configurable: true,
	});
	const tag = (constructor, name) => Object.defineProperty(constructor.prototype, Symbol.toStringTag, {
		value: name,
		configurable: true,
	});
	const toUSV = (value) => `${value}`.toWellFormed();
	const required = (count, given, what) => {
		if (given < count) {
			throw new TypeError(`${what} needs ${count} argument${count > 1 ? 's' : ''}, got ${given}`);
		}
	};

	const makeSet = (base, chars) => {
		const result = base
			? base.slice()
			: Array.from({ length: 128 }, (_, code) => code < 0x20 || code === 0x7f);
		for (const char of chars) {
			result[char.charCodeAt(0)] = true;
		}
		return result;
	};
	const C0_SET = makeSet(null, '');
	const FRAGMENT_SET = makeSet(C0_SET, ' "<>`');
	const QUERY_SET = makeSet(C0_SET, ' "#<>');
	const SPECIAL_QUERY_SET = makeSet(QUERY_SET, '\'');
	const PATH_SET = makeSet(QUERY_SET, '?^`{}');
	const USERINFO_SET = makeSet(PATH_SET, '/:;=@[\\]^|');
	const COMPONENT_SET = makeSet(USERINFO_SET, '$%&+,');
	const FORM_SET = makeSet(COMPONENT_SET, '!\'()~');
	const HEX = Array.from({ length: 256 }, (_, byte) => '%' + byte.toString(16).toUpperCase().padStart(2, '0'));

	const utf8Bytes = (string) => {
		const result = [];
		for (const char of string) {
			const code = char.codePointAt(0);
			if (code < 0x80) {
				result.push(code);
			} else if (code < 0x800) {
				result.push(0xc0 | (code >> 6), 0x80 | (code & 63));
			} else if (code < 0x10000) {
				result.push(0xe0 | (code >> 12), 0x80 | ((code >> 6) & 63), 0x80 | (code & 63));
			} else {
				result.push(0xf0 | (code >> 18), 0x80 | ((code >> 12) & 63), 0x80 | ((code >> 6) & 63), 0x80 | (code & 63));
			}
		}
		return result;
	};
	const utf8Decode = (bytes) => {
		let result = '';
		const count = bytes.length;
		let i = 0;
		while (i < count) {
			const first = bytes[i];
			if (first < 0x80) {
				result += String.fromCharCode(first);
				++i;
				continue;
			}
			let need = 0;
			let code = 0;
			if (first >= 0xc2 && first <= 0xdf) {
				need = 1;
				code = first & 0x1f;
			} else if (first >= 0xe0 && first <= 0xef) {
				need = 2;
				code = first & 0x0f;
			} else if (first >= 0xf0 && first <= 0xf4) {
				need = 3;
				code = first & 0x07;
			} else {
				result += '\ufffd';
				++i;
				continue;
			}
			let lower = (first === 0xe0) ? 0xa0 : (first === 0xf0) ? 0x90 : 0x80;
			let upper = (first === 0xed) ? 0x9f : (first === 0xf4) ? 0x8f : 0xbf;
			let j = i + 1;
			let valid = true;
			for (let k = 0; k !== need; ++k, ++j) {
				const next = bytes[j];
				if (j >= count || next < lower || next > upper) {
					valid = false;
					break;
				}
				lower = 0x80;
				upper = 0xbf;
				code = (code << 6) | (next & 0x3f);
			}
			result += valid ? String.fromCodePoint(code) : '\ufffd';
			i = j;
		}
		return result;
	};
	const percentEncode = (string, encodeSet, spaceAsPlus = false) => {
		let result = '';
		for (const char of string) {
			const code = char.codePointAt(0);
			if (code >= 0x80) {
				for (const byte of utf8Bytes(char)) {
					result += HEX[byte];
				}
			} else if (spaceAsPlus && code === 0x20) {
				result += '+';
			} else {
				result += encodeSet[code] ? HEX[code] : char;
			}
		}
		return result;
	};
	const isHexByte = (byte) => (byte >= 0x30 && byte <= 0x39)
		|| (byte >= 0x41 && byte <= 0x46)
		|| (byte >= 0x61 && byte <= 0x66);
	const percentDecode = (string) => {
		if (!string.includes('%')) {
			return string;
		}
		const bytes = utf8Bytes(string);
		const result = [];
		for (let i = 0; i < bytes.length; ++i) {
			if (bytes[i] === 0x25
				&& i + 2 < bytes.length
				&& isHexByte(bytes[i + 1])
				&& isHexByte(bytes[i + 2])) {
				result.push(parseInt(String.fromCharCode(bytes[i + 1], bytes[i + 2]), 16));
				i += 2;
			} else {
				result.push(bytes[i]);
			}
		}
		return utf8Decode(result);
	};

	const parseForm = (input) => {
		const result = [];
		for (const sequence of input.split('&')) {
			if (!sequence) {
				continue;
			}
			const at = sequence.indexOf('=');
			const name = (at < 0) ? sequence : sequence.slice(0, at);
			const value = (at < 0) ? '' : sequence.slice(at + 1);
			result.push([
				percentDecode(name.replaceAll('+', ' ')),
				percentDecode(value.replaceAll('+', ' ')),
			]);
		}
		return result;
	};
	const serializeForm = (list) => list.map(([name, value]) => percentEncode(name, FORM_SET, true)
		+ '='
		+ percentEncode(value, FORM_SET, true)).join('&');

	const punycodeDigit = (digit) => String.fromCharCode(digit + 22 + 75 * (digit < 26));
	const punycodeAdapt = (delta, points, first) => {
		delta = first ? Math.floor(delta / 700) : (delta >> 1);
		delta += Math.floor(delta / points);
		let k = 0;
		while (delta > 455) {
			delta = Math.floor(delta / 35);
			k += 36;
		}
		return k + Math.floor((36 * delta) / (delta + 38));
	};
	const punycode = (input) => {
		const codes = Array.from(input, (char) => char.codePointAt(0));
		let result = codes.filter((code) => code < 0x80).map((code) => String.fromCharCode(code)).join('');
		const basic = result.length;
		if (basic) {
			result += '-';
		}
		let n = 0x80;
		let delta = 0;
		let bias = 72;
		let handled = basic;
		while (handled < codes.length) {
			let next = Infinity;
			for (const code of codes) {
				if (code >= n && code < next) {
					next = code;
				}
			}
			delta += (next - n) * (handled + 1);
			n = next;
			for (const code of codes) {
				if (code < n) {
					++delta;
				} else if (code === n) {
					let q = delta;
					for (let k = 36; ; k += 36) {
						const t = (k <= bias) ? 1 : (k >= bias + 26) ? 26 : (k - bias);
						if (q < t) {
							break;
						}
						result += punycodeDigit(t + ((q - t) % (36 - t)));
						q = Math.floor((q - t) / (36 - t));
					}
					result += punycodeDigit(q);
					bias = punycodeAdapt(delta, handled + 1, handled === basic);
					delta = 0;
					++handled;
				}
			}
			++delta;
			++n;
		}
		return result;
	};
	const NON_ASCII = /[^\0-\x7f]/;
	const DISALLOWED = /[\x80-\x9f\ue000-\uf8ff\ufdd0-\ufdef\ufffd\ufffe\uffff\u{1fffe}\u{1ffff}\u{2fffe}\u{2ffff}\u{3fffe}\u{3ffff}\u{4fffe}\u{4ffff}\u{5fffe}\u{5ffff}\u{6fffe}\u{6ffff}\u{7fffe}\u{7ffff}\u{8fffe}\u{8ffff}\u{9fffe}\u{9ffff}\u{afffe}\u{affff}\u{bfffe}\u{bffff}\u{cfffe}\u{cffff}\u{dfffe}\u{dffff}\u{efffe}\u{effff}\u{f0000}-\u{10ffff}]/u;
	const domainToASCII = (domain) => {
		let mapped = domain;
		if (NON_ASCII.test(mapped)) {
			mapped = mapped
				.replace(/[\u00ad\u034f\u180b-\u180d\u200b\u2060\ufe00-\ufe0f\ufeff]/g, '')
				.normalize('NFKC')
				.replace(/[\u3002\uff0e\uff61]/g, '.');
			if (DISALLOWED.test(mapped)) {
				return null;
			}
		}
		return mapped.toLowerCase().split('.').map((label) => NON_ASCII.test(label)
			? 'xn--' + punycode(label)
			: label).join('.');
	};

	const FORBIDDEN_HOST = new Set([0x00, 0x09, 0x0a, 0x0d, 0x20, 0x23, 0x2f, 0x3a, 0x3c, 0x3e, 0x3f, 0x40, 0x5b, 0x5c, 0x5d, 0x5e, 0x7c]);
	const forbiddenDomain = (code) => FORBIDDEN_HOST.has(code) || code <= 0x1f || code === 0x25 || code === 0x7f;
	const parseIPv4Number = (input) => {
		if (input === '') {
			return null;
		}
		let radix = 10;
		if (input.length >= 2 && (input.startsWith('0x') || input.startsWith('0X'))) {
			input = input.slice(2);
			radix = 16;
		} else if (input.length >= 2 && input[0] === '0') {
			input = input.slice(1);
			radix = 8;
		}
		if (input === '') {
			return 0;
		}
		const pattern = (radix === 10) ? /^[0-9]+$/ : (radix === 16) ? /^[0-9a-f]+$/i : /^[0-7]+$/;
		return pattern.test(input) ? parseInt(input, radix) : null;
	};
	const endsInNumber = (input) => {
		const parts = input.split('.');
		if (parts.at(-1) === '') {
			if (parts.length === 1) {
				return false;
			}
			parts.pop();
		}
		const last = parts.at(-1);
		return (last !== '' && /^[0-9]+$/.test(last)) || parseIPv4Number(last) !== null;
	};
	const parseIPv4 = (input) => {
		const parts = input.split('.');
		if (parts.at(-1) === '' && parts.length > 1) {
			parts.pop();
		}
		if (parts.length > 4) {
			return null;
		}
		const numbers = [];
		for (const part of parts) {
			const number = parseIPv4Number(part);
			if (number === null) {
				return null;
			}
			numbers.push(number);
		}
		const last = numbers.pop();
		if (numbers.some((number) => number > 255) || last >= 256 ** (4 - numbers.length)) {
			return null;
		}
		return numbers.reduce((sum, number, index) => sum + number * 256 ** (3 - index), last);
	};
	const serializeIPv4 = (address) => [
		address >>> 24,
		(address >>> 16) & 255,
		(address >>> 8) & 255,
		address & 255,
	].join('.');
	const isDigit = (char) => char !== undefined && char >= '0' && char <= '9';
	const isHexChar = (char) => char !== undefined && /^[0-9a-f]$/i.test(char);
	const parseIPv6 = (input) => {
		const address = [0, 0, 0, 0, 0, 0, 0, 0];
		let piece = 0;
		let compress = null;
		let pointer = 0;
		if (input[pointer] === ':') {
			if (input[pointer + 1] !== ':') {
				return null;
			}
			pointer += 2;
			compress = ++piece;
		}
		while (input[pointer] !== undefined) {
			if (piece === 8) {
				return null;
			}
			if (input[pointer] === ':') {
				if (compress !== null) {
					return null;
				}
				++pointer;
				compress = ++piece;
				continue;
			}
			let value = 0;
			let length = 0;
			while (length < 4 && isHexChar(input[pointer])) {
				value = value * 0x10 + parseInt(input[pointer], 16);
				++pointer;
				++length;
			}
			if (input[pointer] === '.') {
				if (length === 0) {
					return null;
				}
				pointer -= length;
				if (piece > 6) {
					return null;
				}
				let seen = 0;
				while (input[pointer] !== undefined) {
					let part = null;
					if (seen > 0) {
						if (input[pointer] === '.' && seen < 4) {
							++pointer;
						} else {
							return null;
						}
					}
					if (!isDigit(input[pointer])) {
						return null;
					}
					while (isDigit(input[pointer])) {
						const number = Number(input[pointer]);
						if (part === null) {
							part = number;
						} else if (part === 0) {
							return null;
						} else {
							part = part * 10 + number;
						}
						if (part > 255) {
							return null;
						}
						++pointer;
					}
					address[piece] = address[piece] * 0x100 + part;
					++seen;
					if (seen === 2 || seen === 4) {
						++piece;
					}
				}
				if (seen !== 4) {
					return null;
				}
				break;
			} else if (input[pointer] === ':') {
				++pointer;
				if (input[pointer] === undefined) {
					return null;
				}
			} else if (input[pointer] !== undefined) {
				return null;
			}
			address[piece++] = value;
		}
		if (compress !== null) {
			let swaps = piece - compress;
			piece = 7;
			while (piece !== 0 && swaps > 0) {
				const other = compress + swaps - 1;
				[address[piece], address[other]] = [address[other], address[piece]];
				--piece;
				--swaps;
			}
		} else if (piece !== 8) {
			return null;
		}
		return address;
	};
	const serializeIPv6 = (address) => {
		let compress = -1;
		let longest = 1;
		for (let i = 0; i < 8;) {
			if (address[i] !== 0) {
				++i;
				continue;
			}
			let j = i;
			while (j < 8 && address[j] === 0) {
				++j;
			}
			if (j - i > longest) {
				compress = i;
				longest = j - i;
			}
			i = j;
		}
		let result = '';
		let ignoreZero = false;
		for (let i = 0; i < 8; ++i) {
			if (ignoreZero && address[i] === 0) {
				continue;
			}
			ignoreZero = false;
			if (compress === i) {
				result += (i === 0) ? '::' : ':';
				ignoreZero = true;
				continue;
			}
			result += address[i].toString(16);
			if (i !== 7) {
				result += ':';
			}
		}
		return result;
	};
	const parseHost = (input, opaque) => {
		if (input.startsWith('[')) {
			if (!input.endsWith(']')) {
				return null;
			}
			const address = parseIPv6(input.slice(1, -1));
			return address && `[${serializeIPv6(address)}]`;
		} else if (opaque) {
			for (const char of input) {
				if (FORBIDDEN_HOST.has(char.codePointAt(0))) {
					return null;
				}
			}
			return percentEncode(input, C0_SET);
		}
		const ascii = domainToASCII(percentDecode(input));
		if (ascii === null || ascii === '') {
			return null;
		}
		for (let i = 0; i !== ascii.length; ++i) {
			if (forbiddenDomain(ascii.charCodeAt(i))) {
				return null;
			}
		}
		if (endsInNumber(ascii)) {
			const address = parseIPv4(ascii);
			return (address === null) ? null : serializeIPv4(address);
		}
		return ascii;
	};

	const SPECIAL = new Map([['ftp', 21], ['file', null], ['http', 80], ['https', 443], ['ws', 80], ['wss', 443]]);
	const isSpecial = (scheme) => SPECIAL.has(scheme);
	const defaultPort = (scheme) => SPECIAL.get(scheme) ?? null;
	const isAlpha = (code) => (code >= 0x41 && code <= 0x5a) || (code >= 0x61 && code <= 0x7a);
	const isDriveLetter = (string) => typeof string === 'string'
		&& string.length === 2
		&& isAlpha(string.charCodeAt(0))
		&& (string[1] === ':' || string[1] === '|');
	const isNormalizedDrive = (string) => isDriveLetter(string) && string[1] === ':';
	const startsWithDrive = (codes, pointer) => codes.length - pointer >= 2
		&& isDriveLetter(codes[pointer] + codes[pointer + 1])
		&& (codes.length - pointer === 2 || '/\\?#'.includes(codes[pointer + 2]));
	const isSingleDot = (segment) => segment === '.' || segment.toLowerCase() === '%2e';
	const isDoubleDot = (segment) => ['..', '.%2e', '%2e.', '%2e%2e'].includes(segment.toLowerCase());
	const hasOpaquePath = (url) => typeof url.path === 'string';
	const hasCredentials = (url) => url.username !== '' || url.password !== '';
	const cannotHaveCredentials = (url) => url.host === null || url.host === '' || url.scheme === 'file';
	const shortenPath = (url) => {
		if (url.scheme === 'file' && url.path.length === 1 && isNormalizedDrive(url.path[0])) {
			return;
		}
		url.path.pop();
	};

	const SCHEME_START = 1;
	const SCHEME = 2;
	const NO_SCHEME = 3;
	const SPECIAL_RELATIVE_OR_AUTHORITY = 4;
	const PATH_OR_AUTHORITY = 5;
	const RELATIVE = 6;
	const RELATIVE_SLASH = 7;
	const SPECIAL_AUTHORITY_SLASHES = 8;
	const SPECIAL_AUTHORITY_IGNORE_SLASHES = 9;
	const AUTHORITY = 10;
	const HOST = 11;
	const HOSTNAME = 12;
	const PORT = 13;
	const FILE = 14;
	const FILE_SLASH = 15;
	const FILE_HOST = 16;
	const PATH_START = 17;
	const PATH = 18;
	const OPAQUE_PATH = 19;
	const QUERY = 20;
	const FRAGMENT = 21;

	const parseURL = (input, base = null, given = null, override = 0) => {
		let url = given;
		if (!url) {
			url = {
				scheme: '',
				username: '',
				password: '',
				host: null,
				port: null,
				path: [],
				query: null,
				fragment: null,
			};
			input = input.replace(/^[\0-\x20]+|[\0-\x20]+$/g, '');
		}
		const codes = Array.from(input.replace(/[\t\n\r]/g, ''));
		let state = override || SCHEME_START;
		let buffer = '';
		let atSignSeen = false;
		let insideBrackets = false;
		let passwordTokenSeen = false;
		for (let pointer = 0; ; ++pointer) {
			const c = codes[pointer];
			const code = (c === undefined) ? -1 : c.codePointAt(0);
			const special = isSpecial(url.scheme);
			switch (state) {
			case SCHEME_START:
				if (isAlpha(code)) {
					buffer += c.toLowerCase();
					state = SCHEME;
				} else if (!override) {
					state = NO_SCHEME;
					--pointer;
				} else {
					return null;
				}
				break;
			case SCHEME:
				if (isAlpha(code) || (code >= 0x30 && code <= 0x39) || c === '+' || c === '-' || c === '.') {
					buffer += c.toLowerCase();
				} else if (c === ':') {
					if (override) {
						if (special !== isSpecial(buffer)
							|| ((hasCredentials(url) || url.port !== null) && buffer === 'file')
							|| (url.scheme === 'file' && url.host === '')) {
							return url;
						}
					}
					url.scheme = buffer;
					if (override) {
						if (url.port === defaultPort(url.scheme)) {
							url.port = null;
						}
						return url;
					}
					buffer = '';
					if (url.scheme === 'file') {
						state = FILE;
					} else if (isSpecial(url.scheme) && base && base.scheme === url.scheme) {
						state = SPECIAL_RELATIVE_OR_AUTHORITY;
					} else if (isSpecial(url.scheme)) {
						state = SPECIAL_AUTHORITY_SLASHES;
					} else if (codes[pointer + 1] === '/') {
						state = PATH_OR_AUTHORITY;
						++pointer;
					} else {
						url.path = '';
						state = OPAQUE_PATH;
					}
				} else if (!override) {
					buffer = '';
					state = NO_SCHEME;
					pointer = -1;
				} else {
					return null;
				}
				break;
			case NO_SCHEME:
				if (!base || (hasOpaquePath(base) && c !== '#')) {
					return null;
				} else if (hasOpaquePath(base)) {
					url.scheme = base.scheme;
					url.path = base.path;
					url.query = base.query;
					url.fragment = '';
					state = FRAGMENT;
				} else {
					state = (base.scheme === 'file') ? FILE : RELATIVE;
					--pointer;
				}
				break;
			case SPECIAL_RELATIVE_OR_AUTHORITY:
				if (c === '/' && codes[pointer + 1] === '/') {
					state = SPECIAL_AUTHORITY_IGNORE_SLASHES;
					++pointer;
				} else {
					state = RELATIVE;
					--pointer;
				}
				break;
			case PATH_OR_AUTHORITY:
				if (c === '/') {
					state = AUTHORITY;
				} else {
					state = PATH;
					--pointer;
				}
				break;
			case RELATIVE:
				url.scheme = base.scheme;
				if (c === '/' || (isSpecial(url.scheme) && c === '\\')) {
					state = RELATIVE_SLASH;
				} else {
					url.username = base.username;
					url.password = base.password;
					url.host = base.host;
					url.port = base.port;
					url.path = base.path.slice();
					url.query = base.query;
					if (c === '?') {
						url.query = '';
						state = QUERY;
					} else if (c === '#') {
						url.fragment = '';
						state = FRAGMENT;
					} else if (c !== undefined) {
						url.query = null;
						shortenPath(url);
						state = PATH;
						--pointer;
					}
				}
				break;
			case RELATIVE_SLASH:
				if (special && (c === '/' || c === '\\')) {
					state = SPECIAL_AUTHORITY_IGNORE_SLASHES;
				} else if (c === '/') {
					state = AUTHORITY;
				} else {
					url.username = base.username;
					url.password = base.password;
					url.host = base.host;
					url.port = base.port;
					state = PATH;
					--pointer;
				}
				break;
			case SPECIAL_AUTHORITY_SLASHES:
				state = SPECIAL_AUTHORITY_IGNORE_SLASHES;
				if (c === '/' && codes[pointer + 1] === '/') {
					++pointer;
				} else {
					--pointer;
				}
				break;
			case SPECIAL_AUTHORITY_IGNORE_SLASHES:
				if (c !== '/' && c !== '\\') {
					state = AUTHORITY;
					--pointer;
				}
				break;
			case AUTHORITY:
				if (c === '@') {
					if (atSignSeen) {
						buffer = '%40' + buffer;
					}
					atSignSeen = true;
					for (const char of buffer) {
						if (char === ':' && !passwordTokenSeen) {
							passwordTokenSeen = true;
							continue;
						}
						const encoded = percentEncode(char, USERINFO_SET);
						if (passwordTokenSeen) {
							url.password += encoded;
						} else {
							url.username += encoded;
						}
					}
					buffer = '';
				} else if (c === undefined || c === '/' || c === '?' || c === '#' || (special && c === '\\')) {
					if (atSignSeen && buffer === '') {
						return null;
					}
					pointer -= Array.from(buffer).length + 1;
					buffer = '';
					state = HOST;
				} else {
					buffer += c;
				}
				break;
			case HOST:
			case HOSTNAME:
				if (override && url.scheme === 'file') {
					--pointer;
					state = FILE_HOST;
				} else if (c === ':' && !insideBrackets) {
					if (buffer === '' || override === HOSTNAME) {
						return null;
					}
					const host = parseHost(buffer, !special);
					if (host === null) {
						return null;
					}
					url.host = host;
					buffer = '';
					state = PORT;
				} else if (c === undefined || c === '/' || c === '?' || c === '#' || (special && c === '\\')) {
					--pointer;
					if (special && buffer === '') {
						return null;
					} else if (override && buffer === '' && (hasCredentials(url) || url.port !== null)) {
						return null;
					}
					const host = parseHost(buffer, !special);
					if (host === null) {
						return null;
					}
					url.host = host;
					buffer = '';
					state = PATH_START;
					if (override) {
						return url;
					}
				} else {
					if (c === '[') {
						insideBrackets = true;
					} else if (c === ']') {
						insideBrackets = false;
					}
					buffer += c;
				}
				break;
			case PORT:
				if (code >= 0x30 && code <= 0x39) {
					buffer += c;
				} else if (c === undefined || c === '/' || c === '?' || c === '#' || (special && c === '\\') || override) {
					if (buffer !== '') {
						const port = parseInt(buffer, 10);
						if (port > 65535) {
							return null;
						}
						url.port = (port === defaultPort(url.scheme)) ? null : port;
						buffer = '';
						if (override) {
							return url;
						}
					}
					if (override) {
						return null;
					}
					state = PATH_START;
					--pointer;
				} else {
					return null;
				}
				break;
			case FILE:
				url.scheme = 'file';
				url.host = '';
				if (c === '/' || c === '\\') {
					state = FILE_SLASH;
				} else if (base && base.scheme === 'file') {
					url.host = base.host;
					url.path = base.path.slice();
					url.query = base.query;
					if (c === '?') {
						url.query = '';
						state = QUERY;
					} else if (c === '#') {
						url.fragment = '';
						state = FRAGMENT;
					} else if (c !== undefined) {
						url.query = null;
						if (startsWithDrive(codes, pointer)) {
							url.path = [];
						} else {
							shortenPath(url);
						}
						state = PATH;
						--pointer;
					}
				} else {
					state = PATH;
					--pointer;
				}
				break;
			case FILE_SLASH:
				if (c === '/' || c === '\\') {
					state = FILE_HOST;
				} else {
					if (base && base.scheme === 'file') {
						url.host = base.host;
						if (!startsWithDrive(codes, pointer) && isNormalizedDrive(base.path[0])) {
							url.path.push(base.path[0]);
						}
					}
					state = PATH;
					--pointer;
				}
				break;
			case FILE_HOST:
				if (c === undefined || c === '/' || c === '\\' || c === '?' || c === '#') {
					--pointer;
					if (!override && isDriveLetter(buffer)) {
						state = PATH;
					} else if (buffer === '') {
						url.host = '';
						if (override) {
							return url;
						}
						state = PATH_START;
					} else {
						const host = parseHost(buffer, !special);
						if (host === null) {
							return null;
						}
						url.host = (host === 'localhost') ? '' : host;
						if (override) {
							return url;
						}
						buffer = '';
						state = PATH_START;
					}
				} else {
					buffer += c;
				}
				break;
			case PATH_START:
				if (special) {
					state = PATH;
					if (c !== '/' && c !== '\\') {
						--pointer;
					}
				} else if (!override && c === '?') {
					url.query = '';
					state = QUERY;
				} else if (!override && c === '#') {
					url.fragment = '';
					state = FRAGMENT;
				} else if (c !== undefined) {
					state = PATH;
					if (c !== '/') {
						--pointer;
					}
				} else if (override && url.host === null) {
					url.path.push('');
				}
				break;
			case PATH: {
				const slash = c === '/' || (special && c === '\\');
				if (c === undefined || slash || (!override && (c === '?' || c === '#'))) {
					if (isDoubleDot(buffer)) {
						shortenPath(url);
						if (!slash) {
							url.path.push('');
						}
					} else if (isSingleDot(buffer)) {
						if (!slash) {
							url.path.push('');
						}
					} else {
						if (url.scheme === 'file' && url.path.length === 0 && isDriveLetter(buffer)) {
							buffer = buffer[0] + ':';
						}
						url.path.push(buffer);
					}
					buffer = '';
					if (c === '?') {
						url.query = '';
						state = QUERY;
					} else if (c === '#') {
						url.fragment = '';
						state = FRAGMENT;
					}
				} else {
					buffer += percentEncode(c, PATH_SET);
				}
				break;
			}
			case OPAQUE_PATH:
				if (c === '?') {
					url.query = '';
					state = QUERY;
				} else if (c === '#') {
					url.fragment = '';
					state = FRAGMENT;
				} else if (c === ' ') {
					const next = codes[pointer + 1];
					url.path += (next === '?' || next === '#') ? '%20' : ' ';
				} else if (c !== undefined) {
					url.path += percentEncode(c, C0_SET);
				}
				break;
			case QUERY:
				if ((!override && c === '#') || c === undefined) {
					url.query += percentEncode(buffer, special ? SPECIAL_QUERY_SET : QUERY_SET);
					buffer = '';
					if (c === '#') {
						url.fragment = '';
						state = FRAGMENT;
					}
				} else {
					buffer += c;
				}
				break;
			case FRAGMENT:
				if (c !== undefined) {
					url.fragment += percentEncode(c, FRAGMENT_SET);
				}
				break;
			}
			if (pointer >= codes.length) {
				break;
			}
		}
		return url;
	};
	const serializePath = (url) => hasOpaquePath(url)
		? url.path
		: url.path.map((segment) => '/' + segment).join('');
	const serializeURL = (url) => {
		let result = url.scheme + ':';
		if (url.host !== null) {
			result += '//';
			if (hasCredentials(url)) {
				result += url.username;
				if (url.password !== '') {
					result += ':' + url.password;
				}
				result += '@';
			}
			result += url.host;
			if (url.port !== null) {
				result += ':' + url.port;
			}
		} else if (!hasOpaquePath(url) && url.path.length > 1 && url.path[0] === '') {
			result += '/.';
		}
		result += serializePath(url);
		if (url.query !== null) {
			result += '?' + url.query;
		}
		if (url.fragment !== null) {
			result += '#' + url.fragment;
		}
		return result;
	};
	const serializeOrigin = (url) => {
		if (url.scheme === 'blob') {
			const inner = parseURL(serializePath(url));
			return (inner && (inner.scheme === 'http' || inner.scheme === 'https'))
				? serializeOrigin(inner)
				: 'null';
		} else if (isSpecial(url.scheme) && url.scheme !== 'file') {
			return url.scheme + '://' + url.host + ((url.port === null) ? '' : ':' + url.port);
		}
		return 'null';
	};
	const parseWithBase = (url, base) => {
		const input = toUSV(url);
		const baseInput = (base === undefined) ? undefined : toUSV(base);
		let parsedBase = null;
		if (baseInput !== undefined) {
			parsedBase = parseURL(baseInput);
			if (!parsedBase) {
				return null;
			}
		}
		return parseURL(input, parsedBase);
	};

	let bindParams;
	let setParamsList;
	let setURLQuery;
	const platformBrands = [];

	class URLSearchParams {
		#list = [];
		#url = null;

		constructor(init = '') {
			if (init !== null && (typeof init === 'object' || typeof init === 'function')) {
				const iterator = init[Symbol.iterator];
				if (iterator !== undefined && iterator !== null) {
					if (typeof iterator !== 'function') {
						throw new TypeError('URLSearchParams: the init iterator is not a function');
					}
					for (const pair of init) {
						if (pair === null || (typeof pair !== 'object' && typeof pair !== 'function')) {
							throw new TypeError('URLSearchParams: each pair must be a [name, value] sequence');
						}
						const items = Array.from(pair);
						if (items.length !== 2) {
							throw new TypeError('URLSearchParams: each pair must have exactly two items');
						}
						this.#list.push([toUSV(items[0]), toUSV(items[1])]);
					}
				} else {
					const record = new Map();
					for (const key of Reflect.ownKeys(init)) {
						if (typeof key !== 'string') {
							continue;
						}
						const descriptor = Reflect.getOwnPropertyDescriptor(init, key);
						if (descriptor?.enumerable) {
							record.set(toUSV(key), toUSV(init[key]));
						}
					}
					this.#list = [...record];
				}
			} else {
				const string = toUSV(init);
				this.#list = parseForm(string.startsWith('?') ? string.slice(1) : string);
			}
		}

		get size() {
			return this.#list.length;
		}

		append(name, value) {
			required(2, arguments.length, 'URLSearchParams.append');
			this.#list.push([toUSV(name), toUSV(value)]);
			this.#update();
		}

		delete(name, value) {
			required(1, arguments.length, 'URLSearchParams.delete');
			const key = toUSV(name);
			if (value === undefined) {
				this.#list = this.#list.filter((pair) => pair[0] !== key);
			} else {
				const exact = toUSV(value);
				this.#list = this.#list.filter((pair) => pair[0] !== key || pair[1] !== exact);
			}
			this.#update();
		}

		get(name) {
			required(1, arguments.length, 'URLSearchParams.get');
			const key = toUSV(name);
			return this.#list.find((pair) => pair[0] === key)?.[1] ?? null;
		}

		getAll(name) {
			required(1, arguments.length, 'URLSearchParams.getAll');
			const key = toUSV(name);
			return this.#list.filter((pair) => pair[0] === key).map((pair) => pair[1]);
		}

		has(name, value) {
			required(1, arguments.length, 'URLSearchParams.has');
			const key = toUSV(name);
			if (value === undefined) {
				return this.#list.some((pair) => pair[0] === key);
			}
			const exact = toUSV(value);
			return this.#list.some((pair) => pair[0] === key && pair[1] === exact);
		}

		set(name, value) {
			required(2, arguments.length, 'URLSearchParams.set');
			const key = toUSV(name);
			const text = toUSV(value);
			const index = this.#list.findIndex((pair) => pair[0] === key);
			if (index < 0) {
				this.#list.push([key, text]);
			} else {
				this.#list[index] = [key, text];
				this.#list = this.#list.filter((pair, i) => i <= index || pair[0] !== key);
			}
			this.#update();
		}

		sort() {
			this.#list.sort((a, b) => (a[0] < b[0]) ? -1 : (a[0] > b[0]) ? 1 : 0);
			this.#update();
		}

		forEach(callback, thisArg) {
			if (typeof callback !== 'function') {
				throw new TypeError('URLSearchParams.forEach needs a function');
			}
			for (let i = 0; i < this.#list.length; ++i) {
				const [name, value] = this.#list[i];
				callback.call(thisArg, value, name, this);
			}
		}

		*entries() {
			for (let i = 0; i < this.#list.length; ++i) {
				const [name, value] = this.#list[i];
				yield [name, value];
			}
		}

		*keys() {
			for (let i = 0; i < this.#list.length; ++i) {
				yield this.#list[i][0];
			}
		}

		*values() {
			for (let i = 0; i < this.#list.length; ++i) {
				yield this.#list[i][1];
			}
		}

		toString() {
			return serializeForm(this.#list);
		}

		#update() {
			if (this.#url) {
				const query = serializeForm(this.#list);
				setURLQuery(this.#url, (query === '') ? null : query);
			}
		}

		static {
			bindParams = (params, url, list) => {
				params.#url = url;
				params.#list = list;
			};
			setParamsList = (params, list) => {
				params.#list = list;
			};
			platformBrands.push((value) => #list in value);
		}
	}
	Object.defineProperty(URLSearchParams.prototype, Symbol.iterator, {
		value: URLSearchParams.prototype.entries,
		writable: true,
		configurable: true,
	});
	tag(URLSearchParams, 'URLSearchParams');

	const queryList = (record) => (record.query === null) ? [] : parseForm(record.query);

	class URL {
		#url;
		#params;

		constructor(url, base) {
			required(1, arguments.length, 'URL');
			const record = parseWithBase(url, base);
			if (!record) {
				throw new TypeError(`invalid url: ${toUSV(url)}`);
			}
			this.#url = record;
			this.#params = new URLSearchParams();
			bindParams(this.#params, this, queryList(record));
		}

		static canParse(url, base) {
			required(1, arguments.length, 'URL.canParse');
			return parseWithBase(url, base) !== null;
		}

		static parse(url, base) {
			required(1, arguments.length, 'URL.parse');
			const record = parseWithBase(url, base);
			if (!record) {
				return null;
			}
			const result = new URL('about:blank');
			result.#url = record;
			setParamsList(result.#params, queryList(record));
			return result;
		}

		get href() {
			return serializeURL(this.#url);
		}

		set href(value) {
			const input = toUSV(value);
			const record = parseURL(input);
			if (!record) {
				throw new TypeError(`invalid url: ${input}`);
			}
			this.#url = record;
			setParamsList(this.#params, queryList(record));
		}

		get origin() {
			return serializeOrigin(this.#url);
		}

		get protocol() {
			return this.#url.scheme + ':';
		}

		set protocol(value) {
			this.#change(toUSV(value) + ':', SCHEME_START);
		}

		get username() {
			return this.#url.username;
		}

		set username(value) {
			const input = toUSV(value);
			if (!cannotHaveCredentials(this.#url)) {
				this.#url.username = percentEncode(input, USERINFO_SET);
			}
		}

		get password() {
			return this.#url.password;
		}

		set password(value) {
			const input = toUSV(value);
			if (!cannotHaveCredentials(this.#url)) {
				this.#url.password = percentEncode(input, USERINFO_SET);
			}
		}

		get host() {
			const { host, port } = this.#url;
			return (host === null) ? '' : (port === null) ? host : `${host}:${port}`;
		}

		set host(value) {
			const input = toUSV(value);
			if (!hasOpaquePath(this.#url)) {
				this.#change(input, HOST);
			}
		}

		get hostname() {
			return this.#url.host ?? '';
		}

		set hostname(value) {
			const input = toUSV(value);
			if (!hasOpaquePath(this.#url)) {
				this.#change(input, HOSTNAME);
			}
		}

		get port() {
			return (this.#url.port === null) ? '' : String(this.#url.port);
		}

		set port(value) {
			const input = toUSV(value);
			if (cannotHaveCredentials(this.#url)) {
				return;
			} else if (input === '') {
				this.#url.port = null;
			} else {
				this.#change(input, PORT);
			}
		}

		get pathname() {
			return serializePath(this.#url);
		}

		set pathname(value) {
			const input = toUSV(value);
			if (!hasOpaquePath(this.#url)) {
				this.#change(input, PATH_START, (copy) => {
					copy.path = [];
				});
			}
		}

		get search() {
			const query = this.#url.query;
			return (query === null || query === '') ? '' : '?' + query;
		}

		set search(value) {
			const input = toUSV(value);
			if (input === '') {
				this.#url.query = null;
				setParamsList(this.#params, []);
				return;
			}
			const stripped = input.startsWith('?') ? input.slice(1) : input;
			this.#change(stripped, QUERY, (copy) => {
				copy.query = '';
			});
			setParamsList(this.#params, parseForm(stripped));
		}

		get searchParams() {
			return this.#params;
		}

		get hash() {
			const fragment = this.#url.fragment;
			return (fragment === null || fragment === '') ? '' : '#' + fragment;
		}

		set hash(value) {
			const input = toUSV(value);
			if (input === '') {
				this.#url.fragment = null;
				return;
			}
			const stripped = input.startsWith('#') ? input.slice(1) : input;
			this.#change(stripped, FRAGMENT, (copy) => {
				copy.fragment = '';
			});
		}

		toString() {
			return serializeURL(this.#url);
		}

		toJSON() {
			return serializeURL(this.#url);
		}

		#change(input, state, prepare) {
			prepare?.(this.#url);
			parseURL(input, null, this.#url, state);
		}

		static {
			setURLQuery = (url, query) => {
				url.#url.query = query;
			};
			platformBrands.push((value) => #url in value);
		}
	}
	tag(URL, 'URL');

	const reportError = function reportError(error) {
		required(1, arguments.length, 'reportError');
		queueMicrotask(() => {
			throw error;
		});
	};

	let eventState;
	const PHASES = { NONE: 0, CAPTURING_PHASE: 1, AT_TARGET: 2, BUBBLING_PHASE: 3 };

	class Event {
		#type;
		#bubbles = false;
		#cancelable = false;
		#composed = false;
		#target = null;
		#currentTarget = null;
		#phase = 0;
		#canceled = false;
		#stopped = false;
		#stoppedImmediately = false;
		#passive = false;
		#dispatching = false;
		#timeStamp;
		#trusted = false;

		constructor(type, eventInitDict) {
			required(1, arguments.length, 'Event');
			this.#type = `${type}`;
			if (eventInitDict !== undefined && eventInitDict !== null) {
				if (typeof eventInitDict !== 'object' && typeof eventInitDict !== 'function') {
					throw new TypeError('Event: the init must be an object');
				}
				this.#bubbles = !!eventInitDict.bubbles;
				this.#cancelable = !!eventInitDict.cancelable;
				this.#composed = !!eventInitDict.composed;
			}
			this.#timeStamp = performance.now();
		}

		get type() {
			return this.#type;
		}

		get target() {
			return this.#target;
		}

		get srcElement() {
			return this.#target;
		}

		get currentTarget() {
			return this.#currentTarget;
		}

		get eventPhase() {
			return this.#phase;
		}

		get bubbles() {
			return this.#bubbles;
		}

		get cancelable() {
			return this.#cancelable;
		}

		get composed() {
			return this.#composed;
		}

		get defaultPrevented() {
			return this.#canceled;
		}

		get isTrusted() {
			return this.#trusted;
		}

		get timeStamp() {
			return this.#timeStamp;
		}

		get returnValue() {
			return !this.#canceled;
		}

		set returnValue(value) {
			if (!value) {
				this.preventDefault();
			}
		}

		get cancelBubble() {
			return this.#stopped;
		}

		set cancelBubble(value) {
			if (value) {
				this.#stopped = true;
			}
		}

		composedPath() {
			return (this.#dispatching && this.#currentTarget) ? [this.#currentTarget] : [];
		}

		preventDefault() {
			if (this.#cancelable && !this.#passive) {
				this.#canceled = true;
			}
		}

		stopPropagation() {
			this.#stopped = true;
		}

		stopImmediatePropagation() {
			this.#stopped = true;
			this.#stoppedImmediately = true;
		}

		initEvent(type, bubbles = false, cancelable = false) {
			required(1, arguments.length, 'Event.initEvent');
			if (this.#dispatching) {
				return;
			}
			this.#type = `${type}`;
			this.#bubbles = !!bubbles;
			this.#cancelable = !!cancelable;
			this.#canceled = false;
			this.#stopped = false;
			this.#stoppedImmediately = false;
			this.#target = null;
		}

		static {
			eventState = {
				is: (value) => value !== null && typeof value === 'object' && #type in value,
				type: (event) => event.#type,
				begin(event, target) {
					if (event.#dispatching) {
						throw new DOMException('the event is already being dispatched', 'InvalidStateError');
					}
					event.#dispatching = true;
					event.#target = target;
					event.#currentTarget = target;
					event.#phase = PHASES.AT_TARGET;
				},
				end(event) {
					event.#dispatching = false;
					event.#currentTarget = null;
					event.#phase = PHASES.NONE;
					event.#stopped = false;
					event.#stoppedImmediately = false;
					event.#passive = false;
				},
				passive(event, value) {
					event.#passive = value;
				},
				stoppedImmediately: (event) => event.#stoppedImmediately,
				canceled: (event) => event.#canceled,
				trusted(event) {
					event.#trusted = true;
					return event;
				},
			};
			platformBrands.push(eventState.is);
		}
	}
	for (const [name, value] of Object.entries(PHASES)) {
		Object.defineProperty(Event, name, { value, enumerable: true });
		Object.defineProperty(Event.prototype, name, { value, enumerable: true });
	}
	tag(Event, 'Event');

	class CustomEvent extends Event {
		#detail;

		constructor(type, eventInitDict) {
			required(1, arguments.length, 'CustomEvent');
			super(type, eventInitDict);
			this.#detail = eventInitDict?.detail ?? null;
		}

		get detail() {
			return this.#detail;
		}
	}
	tag(CustomEvent, 'CustomEvent');

	let isSignal;
	let followSignal;
	let unfollowSignal;
	let signalReason;

	const flattenOptions = (options, full) => {
		if (options === undefined || options === null) {
			return { capture: false, once: false, passive: false, signal: null };
		} else if (typeof options !== 'object' && typeof options !== 'function') {
			return { capture: !!options, once: false, passive: false, signal: null };
		}
		const capture = !!options.capture;
		if (!full) {
			return { capture };
		}
		const signal = options.signal;
		if (signal !== undefined && !isSignal(signal)) {
			throw new TypeError('addEventListener: signal must be an AbortSignal');
		}
		return {
			capture,
			once: !!options.once,
			passive: !!options.passive,
			signal: signal ?? null,
		};
	};

	class EventTarget {
		#listeners = new Map();

		addEventListener(type, callback, options) {
			required(2, arguments.length, 'addEventListener');
			const name = `${type}`;
			const { capture, once, passive, signal } = flattenOptions(options, true);
			if (callback === null || callback === undefined) {
				return;
			} else if (typeof callback !== 'function' && typeof callback !== 'object') {
				throw new TypeError('addEventListener needs a function or an object with handleEvent');
			} else if (signal && signal.aborted) {
				return;
			}
			let list = this.#listeners.get(name);
			if (!list) {
				list = [];
				this.#listeners.set(name, list);
			}
			if (list.some((listener) => listener.callback === callback && listener.capture === capture)) {
				return;
			}
			const listener = { callback, capture, once, passive, signal, abort: null, removed: false };
			list.push(listener);
			if (signal) {
				listener.abort = () => this.#remove(name, listener);
				followSignal(signal, listener.abort);
			}
		}

		removeEventListener(type, callback, options) {
			required(2, arguments.length, 'removeEventListener');
			const name = `${type}`;
			const { capture } = flattenOptions(options, false);
			const listener = this.#listeners.get(name)?.find((item) => item.callback === callback && item.capture === capture);
			if (listener) {
				this.#remove(name, listener);
			}
		}

		dispatchEvent(event) {
			required(1, arguments.length, 'dispatchEvent');
			if (!eventState.is(event)) {
				throw new TypeError('dispatchEvent needs an Event');
			}
			const name = eventState.type(event);
			eventState.begin(event, this);
			try {
				for (const listener of this.#listeners.get(name)?.slice() ?? []) {
					if (listener.removed) {
						continue;
					} else if (listener.once) {
						this.#remove(name, listener);
					}
					eventState.passive(event, listener.passive);
					try {
						const callback = listener.callback;
						if (typeof callback === 'function') {
							callback.call(this, event);
						} else {
							const handleEvent = callback.handleEvent;
							if (typeof handleEvent !== 'function') {
								throw new TypeError(`the '${name}' listener object has no handleEvent method`);
							}
							handleEvent.call(callback, event);
						}
					} catch (error) {
						globalThis.reportError(error);
					}
					eventState.passive(event, false);
					if (eventState.stoppedImmediately(event)) {
						break;
					}
				}
			} finally {
				eventState.end(event);
			}
			return !eventState.canceled(event);
		}

		#remove(name, listener) {
			listener.removed = true;
			const list = this.#listeners.get(name);
			const index = list?.indexOf(listener) ?? -1;
			if (index >= 0) {
				list.splice(index, 1);
				if (!list.length) {
					this.#listeners.delete(name);
				}
			}
			if (listener.signal) {
				unfollowSignal(listener.signal, listener.abort);
			}
		}

		static {
			platformBrands.push((value) => #listeners in value);
		}
	}
	tag(EventTarget, 'EventTarget');

	const INTERNAL = Symbol('internal');
	const abortError = () => new DOMException('signal is aborted without reason', 'AbortError');
	let signalAbort;

	class AbortSignal extends EventTarget {
		#aborted = false;
		#reason = undefined;
		#algorithms = new Set();
		#dependent = false;
		#sources = null;
		#dependents = null;
		#onabort = null;
		#onabortListener = null;

		constructor(token) {
			if (token !== INTERNAL) {
				throw new TypeError('AbortSignal has no constructor: use new AbortController().signal, AbortSignal.abort(), AbortSignal.timeout() or AbortSignal.any()');
			}
			super();
		}

		get aborted() {
			return this.#aborted;
		}

		get reason() {
			return this.#reason;
		}

		throwIfAborted() {
			if (this.#aborted) {
				throw this.#reason;
			}
		}

		get onabort() {
			return this.#onabort;
		}

		set onabort(value) {
			const handler = (typeof value === 'function') ? value : null;
			this.#onabort = handler;
			if (handler && !this.#onabortListener) {
				this.#onabortListener = (event) => this.#onabort?.call(this, event);
				EventTarget.prototype.addEventListener.call(this, 'abort', this.#onabortListener);
			} else if (!handler && this.#onabortListener) {
				EventTarget.prototype.removeEventListener.call(this, 'abort', this.#onabortListener);
				this.#onabortListener = null;
			}
		}

		static abort(reason) {
			const result = new AbortSignal(INTERNAL);
			result.#aborted = true;
			result.#reason = (reason === undefined) ? abortError() : reason;
			return result;
		}

		static timeout(milliseconds) {
			required(1, arguments.length, 'AbortSignal.timeout');
			const delay = Number(milliseconds);
			if (!Number.isFinite(delay) || delay < 0 || delay > Number.MAX_SAFE_INTEGER) {
				throw new TypeError('AbortSignal.timeout needs a non-negative number of milliseconds');
			}
			const result = new AbortSignal(INTERNAL);
			setTimeout(() => {
				signalAbort(result, new DOMException('signal timed out', 'TimeoutError'));
			}, Math.trunc(delay));
			return result;
		}

		static any(signals) {
			required(1, arguments.length, 'AbortSignal.any');
			const list = Array.from(signals);
			for (const signal of list) {
				if (!isSignal(signal)) {
					throw new TypeError('AbortSignal.any needs AbortSignal objects');
				}
			}
			const result = new AbortSignal(INTERNAL);
			const aborted = list.find((signal) => signal.#aborted);
			if (aborted) {
				result.#aborted = true;
				result.#reason = aborted.#reason;
				return result;
			}
			result.#dependent = true;
			result.#sources = new Set();
			const add = (source) => {
				result.#sources.add(source);
				(source.#dependents ??= new Set()).add(result);
			};
			for (const signal of list) {
				if (signal.#dependent) {
					for (const source of signal.#sources ?? []) {
						add(source);
					}
				} else {
					add(signal);
				}
			}
			return result;
		}

		static {
			isSignal = (value) => value !== null && typeof value === 'object' && #aborted in value;
			followSignal = (signal, algorithm) => {
				signal.#algorithms.add(algorithm);
			};
			unfollowSignal = (signal, algorithm) => {
				signal.#algorithms.delete(algorithm);
			};
			signalReason = (signal) => signal.#reason;
			const runSteps = (signal) => {
				const algorithms = [...signal.#algorithms];
				signal.#algorithms.clear();
				for (const algorithm of algorithms) {
					try {
						algorithm();
					} catch (error) {
						globalThis.reportError(error);
					}
				}
				EventTarget.prototype.dispatchEvent.call(signal, eventState.trusted(new Event('abort')));
				for (const source of signal.#sources ?? []) {
					source.#dependents?.delete(signal);
				}
				signal.#sources = null;
				signal.#dependents = null;
			};
			signalAbort = (signal, reason) => {
				if (signal.#aborted) {
					return;
				}
				signal.#aborted = true;
				signal.#reason = (reason === undefined) ? abortError() : reason;
				const dependents = [];
				for (const dependent of signal.#dependents ?? []) {
					if (!dependent.#aborted) {
						dependent.#aborted = true;
						dependent.#reason = signal.#reason;
						dependents.push(dependent);
					}
				}
				runSteps(signal);
				for (const dependent of dependents) {
					runSteps(dependent);
				}
			};
		}
	}
	tag(AbortSignal, 'AbortSignal');

	class AbortController {
		#signal = new AbortSignal(INTERNAL);

		get signal() {
			return this.#signal;
		}

		abort(reason) {
			signalAbort(this.#signal, reason);
		}

		static {
			platformBrands.push((value) => #signal in value);
		}
	}
	tag(AbortController, 'AbortController');

	let checkSignal;
	let abortable;
	let isStream;
	let streamOf;
	let isWritable;
	let writableOf;
	let isBlob;
	let blobBytes;
	let isForm;
	let formEntries;
	let isRequest;
	let requestRecord;
	let headersGuard;

	{
		checkSignal = (signal, what) => {
			if (signal === undefined || signal === null) {
				return null;
			} else if (!isSignal(signal)) {
				throw new TypeError(`${what}: signal must be an AbortSignal`);
			}
			return signal;
		};
		let lastAbortable = 0;
		abortable = (signal, what, start, cancel) => {
			const checked = checkSignal(signal, what);
			if (!checked) {
				return start(0);
			} else if (checked.aborted) {
				return Promise.reject(signalReason(checked));
			}
			const id = ++lastAbortable;
			const pending = start(id);
			return new Promise((resolve, reject) => {
				const abort = () => {
					reject(signalReason(checked));
					cancel(id);
				};
				followSignal(checked, abort);
				Promise.resolve(pending).then((value) => {
					unfollowSignal(checked, abort);
					resolve(value);
				}, (error) => {
					unfollowSignal(checked, abort);
					reject(error);
				});
			});
		};
		Object.defineProperty(globalThis, '__teleAbortable', { value: abortable });
		Object.defineProperty(globalThis, '__teleSignal', {
			value: Object.freeze({
				check: (signal, what) => checkSignal(signal, what),
				follow: (signal, algorithm) => followSignal(signal, algorithm),
				unfollow: (signal, algorithm) => unfollowSignal(signal, algorithm),
				reason: (signal) => signalReason(signal),
			}),
		});
	}

	const deferred = () => {
		let resolve;
		let reject;
		const promise = new Promise((first, second) => {
			resolve = first;
			reject = second;
		});
		return { promise, resolve, reject };
	};
	const handled = (record) => {
		record.promise.catch(() => {});
		return record;
	};
	const rejected = (error) => {
		const result = handled(deferred());
		result.reject(error);
		return result;
	};
	const isBytesSource = (value) => value instanceof ArrayBuffer || ArrayBuffer.isView(value);
	const viewOf = (value) => (value instanceof ArrayBuffer)
		? new Uint8Array(value)
		: new Uint8Array(value.buffer, value.byteOffset, value.byteLength);
	const copyBytes = (value) => viewOf(value).slice();
	const joinBytes = (chunks, total) => {
		if (chunks.length === 1) {
			return chunks[0];
		}
		const result = new Uint8Array(total);
		let offset = 0;
		for (const chunk of chunks) {
			result.set(chunk, offset);
			offset += chunk.length;
		}
		return result;
	};
	const textEncoder = new TextEncoder();
	const encodeText = (text) => textEncoder.encode(toUSV(text));
	const decodeText = (bytes) => {
		const text = new TextDecoder().decode(bytes);
		return (text.charCodeAt(0) === 0xfeff) ? text.slice(1) : text;
	};
	const bufferOf = (bytes) => (bytes.byteOffset === 0 && bytes.byteLength === bytes.buffer.byteLength)
		? bytes.buffer
		: bytes.slice().buffer;

	class Blob {
		#bytes;
		#type;

		constructor(parts = undefined, options = undefined) {
			const type = (options?.type === undefined) ? '' : String(options.type);
			const endings = (options?.endings === undefined) ? 'transparent' : String(options.endings);
			if (endings !== 'transparent' && endings !== 'native') {
				throw new TypeError(`Blob: endings is 'transparent' or 'native', not '${endings}'`);
			}
			const chunks = [];
			let total = 0;
			if (parts !== undefined) {
				if (parts === null || typeof parts !== 'object' || typeof parts[Symbol.iterator] !== 'function') {
					throw new TypeError('Blob: the parts are a sequence');
				}
				for (const part of parts) {
					const bytes = (part !== null && typeof part === 'object' && #bytes in part)
						? part.#bytes
						: isBytesSource(part)
						? copyBytes(part)
						: encodeText(part);
					chunks.push(bytes);
					total += bytes.length;
				}
			}
			this.#bytes = chunks.length ? joinBytes(chunks, total) : new Uint8Array(0);
			this.#type = /^[\x20-\x7e]*$/.test(type) ? type.toLowerCase() : '';
		}

		get size() {
			return this.#bytes.length;
		}

		get type() {
			return this.#type;
		}

		slice(start = undefined, end = undefined, contentType = undefined) {
			const size = this.#bytes.length;
			const clamp = (value, fallback) => {
				if (value === undefined) {
					return fallback;
				}
				const number = Math.trunc(Number(value)) || 0;
				return (number < 0) ? Math.max(size + number, 0) : Math.min(number, size);
			};
			const from = clamp(start, 0);
			const to = Math.max(from, clamp(end, size));
			const result = new Blob([], { type: (contentType === undefined) ? '' : String(contentType) });
			result.#bytes = this.#bytes.subarray(from, to);
			return result;
		}

		async arrayBuffer() {
			return this.#bytes.slice().buffer;
		}

		async bytes() {
			return this.#bytes.slice();
		}

		async text() {
			return decodeText(this.#bytes);
		}

		stream() {
			return bytesStream(this.#bytes);
		}

		static {
			isBlob = (value) => value !== null && typeof value === 'object' && #bytes in value;
			blobBytes = (blob) => blob.#bytes;
			platformBrands.push(isBlob);
		}
	}
	tag(Blob, 'Blob');

	class File extends Blob {
		#name;
		#lastModified;

		constructor(bits, name, options = undefined) {
			required(2, arguments.length, 'File');
			super(bits, options);
			this.#name = toUSV(name);
			const modified = (options?.lastModified === undefined) ? Date.now() : Number(options.lastModified);
			this.#lastModified = Number.isFinite(modified) ? Math.trunc(modified) : 0;
		}

		get name() {
			return this.#name;
		}

		get lastModified() {
			return this.#lastModified;
		}

		get webkitRelativePath() {
			return '';
		}
	}
	tag(File, 'File');

	const formValue = (value, filename, what) => {
		if (isBlob(value)) {
			const file = value instanceof File;
			return (file && filename === undefined)
				? value
				: new File([value], (filename !== undefined) ? filename : file ? value.name : 'blob', {
					type: value.type,
					lastModified: file ? value.lastModified : undefined,
				});
		} else if (isBytesSource(value)) {
			return new File([value], (filename === undefined) ? 'blob' : filename);
		} else if (filename !== undefined) {
			throw new TypeError(`${what}: a file name goes only with a Blob or bytes`);
		}
		return toUSV(value);
	};

	class FormData {
		#list = [];

		constructor(form = undefined) {
			if (form !== undefined) {
				throw new TypeError('FormData: tele has no html forms, append the fields instead');
			}
		}

		append(name, value, filename = undefined) {
			required(2, arguments.length, 'FormData.append');
			this.#list.push([toUSV(name), formValue(value, filename, 'FormData.append')]);
		}

		delete(name) {
			required(1, arguments.length, 'FormData.delete');
			const key = toUSV(name);
			this.#list = this.#list.filter(([entry]) => entry !== key);
		}

		get(name) {
			required(1, arguments.length, 'FormData.get');
			const key = toUSV(name);
			return this.#list.find(([entry]) => entry === key)?.[1] ?? null;
		}

		getAll(name) {
			required(1, arguments.length, 'FormData.getAll');
			const key = toUSV(name);
			return this.#list.filter(([entry]) => entry === key).map(([, value]) => value);
		}

		has(name) {
			required(1, arguments.length, 'FormData.has');
			const key = toUSV(name);
			return this.#list.some(([entry]) => entry === key);
		}

		set(name, value, filename = undefined) {
			required(2, arguments.length, 'FormData.set');
			const key = toUSV(name);
			const entry = [key, formValue(value, filename, 'FormData.set')];
			const index = this.#list.findIndex(([item]) => item === key);
			if (index < 0) {
				this.#list.push(entry);
			} else {
				this.#list = this.#list.filter(([item], i) => i < index || item !== key);
				this.#list.splice(index, 0, entry);
			}
		}

		forEach(callback, thisArg = undefined) {
			if (typeof callback !== 'function') {
				throw new TypeError('FormData.forEach needs a function');
			}
			for (const [name, value] of this.#list.slice()) {
				callback.call(thisArg, value, name, this);
			}
		}

		entries() {
			return this.#list.map(([name, value]) => [name, value])[Symbol.iterator]();
		}

		keys() {
			return this.#list.map(([name]) => name)[Symbol.iterator]();
		}

		values() {
			return this.#list.map(([, value]) => value)[Symbol.iterator]();
		}

		static {
			isForm = (value) => value !== null && typeof value === 'object' && #list in value;
			formEntries = (form) => form.#list;
			platformBrands.push(isForm);
		}
	}
	Object.defineProperty(FormData.prototype, Symbol.iterator, {
		value: FormData.prototype.entries,
		writable: true,
		configurable: true,
	});
	tag(FormData, 'FormData');

	const encodeForm = (form) => {
		const random = crypto.getRandomValues(new Uint8Array(12));
		const boundary = '----teleFormBoundary' + [...random].map((byte) => byte.toString(16).padStart(2, '0')).join('');
		const lines = (text) => text.replace(/\r\n|\r|\n/g, '\r\n');
		const escape = (text) => text.replace(/"/g, '%22').replace(/\r/g, '%0D').replace(/\n/g, '%0A');
		const chunks = [];
		let total = 0;
		const push = (bytes) => {
			chunks.push(bytes);
			total += bytes.length;
		};
		for (const [name, value] of formEntries(form)) {
			const head = `--${boundary}\r\nContent-Disposition: form-data; name="${escape(lines(name))}"`;
			if (typeof value === 'string') {
				push(encodeText(`${head}\r\n\r\n${lines(value)}\r\n`));
			} else {
				push(encodeText(`${head}; filename="${escape(value.name)}"\r\nContent-Type: ${value.type || 'application/octet-stream'}\r\n\r\n`));
				push(blobBytes(value));
				push(encodeText('\r\n'));
			}
		}
		push(encodeText(`--${boundary}--\r\n`));
		const result = new Uint8Array(total);
		let offset = 0;
		for (const chunk of chunks) {
			result.set(chunk, offset);
			offset += chunk.length;
		}
		return { bytes: result, type: `multipart/form-data; boundary=${boundary}` };
	};

	const indexOfBytes = (haystack, needle, from) => {
		const last = haystack.length - needle.length;
		search: for (let i = from; i <= last; ++i) {
			for (let j = 0; j < needle.length; ++j) {
				if (haystack[i + j] !== needle[j]) {
					continue search;
				}
			}
			return i;
		}
		return -1;
	};

	const parseMultipart = (bytes, boundary) => {
		const broken = () => new TypeError('formData: the multipart body is broken');
		const form = new FormData();
		const delimiter = encodeText('--' + boundary);
		const separator = encodeText('\r\n\r\n');
		const unescape = (text) => text.replace(/%22/g, '"').replace(/%0D/gi, '\r').replace(/%0A/gi, '\n');
		let index = indexOfBytes(bytes, delimiter, 0);
		if (index < 0) {
			throw broken();
		}
		while (true) {
			index += delimiter.length;
			if (bytes[index] === 0x2d && bytes[index + 1] === 0x2d) {
				return form;
			} else if (bytes[index] !== 0x0d || bytes[index + 1] !== 0x0a) {
				throw broken();
			}
			index += 2;
			const headEnd = indexOfBytes(bytes, separator, index);
			const next = (headEnd < 0) ? -1 : indexOfBytes(bytes, delimiter, headEnd + 4);
			if (next < 0 || next - 2 < headEnd + 4) {
				throw broken();
			}
			let name = null;
			let filename = null;
			let type = '';
			for (const line of decodeText(bytes.subarray(index, headEnd)).split('\r\n')) {
				const colon = line.indexOf(':');
				if (colon < 0) {
					continue;
				}
				const key = line.slice(0, colon).trim().toLowerCase();
				const value = line.slice(colon + 1).trim();
				if (key === 'content-disposition') {
					name = /;\s*name="([^"]*)"/i.exec(value)?.[1] ?? null;
					filename = /;\s*filename="([^"]*)"/i.exec(value)?.[1] ?? null;
				} else if (key === 'content-type') {
					type = value;
				}
			}
			if (name === null) {
				throw broken();
			}
			const content = bytes.subarray(headEnd + 4, next - 2);
			if (filename === null) {
				form.append(unescape(name), decodeText(content));
			} else {
				form.append(unescape(name), new File([content], unescape(filename), { type }));
			}
			index = next;
		}
	};

	const parseFormData = (bytes, type) => {
		const mime = (type ?? '').toLowerCase();
		if (mime.startsWith('multipart/form-data')) {
			const match = /boundary=(?:"([^"]+)"|([^;\s]+))/i.exec(type);
			if (!match) {
				throw new TypeError('formData: the multipart body has no boundary');
			}
			return parseMultipart(bytes, match[1] ?? match[2]);
		} else if (mime.startsWith('application/x-www-form-urlencoded')) {
			const form = new FormData();
			for (const [name, value] of new URLSearchParams(decodeText(bytes))) {
				form.append(name, value);
			}
			return form;
		}
		throw new TypeError(`formData: a '${type ?? ''}' body isn't form data`);
	};

	const HEADER_NAME = /^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$/;
	const headerName = (name, what) => {
		const text = `${name}`;
		if (!HEADER_NAME.test(text)) {
			throw new TypeError(`${what}: '${text}' is not a valid header name`);
		}
		return text.toLowerCase();
	};
	const headerValue = (value, name, what) => {
		const text = `${value}`.replace(/^[\t\n\r ]+|[\t\n\r ]+$/g, '');
		if (/[\0\r\n]/.test(text)) {
			throw new TypeError(`${what}: the value of '${name}' has a line break or a NUL`);
		}
		return text;
	};

	class Headers {
		#list = [];
		#guard = 'none';

		constructor(init = undefined) {
			if (init === undefined) {
				return;
			} else if (init === null || typeof init !== 'object') {
				throw new TypeError('Headers: init is a Headers, a list of pairs or a record');
			} else if (#list in init) {
				this.#list = init.#list.map(([name, value]) => [name, value]);
			} else if (typeof init[Symbol.iterator] === 'function') {
				for (const pair of init) {
					const items = (pair !== null && typeof pair === 'object') ? Array.from(pair) : null;
					if (!items || items.length !== 2) {
						throw new TypeError('Headers: each header is a [name, value] pair');
					}
					this.append(items[0], items[1]);
				}
			} else {
				for (const key of Object.keys(init)) {
					this.append(key, init[key]);
				}
			}
		}

		#check(what) {
			if (this.#guard === 'immutable') {
				throw new TypeError(`${what}: these headers are read-only`);
			}
		}

		append(name, value) {
			required(2, arguments.length, 'Headers.append');
			const key = headerName(name, 'Headers.append');
			const text = headerValue(value, key, 'Headers.append');
			this.#check('Headers.append');
			this.#list.push([key, text]);
		}

		delete(name) {
			required(1, arguments.length, 'Headers.delete');
			const key = headerName(name, 'Headers.delete');
			this.#check('Headers.delete');
			this.#list = this.#list.filter(([entry]) => entry !== key);
		}

		get(name) {
			required(1, arguments.length, 'Headers.get');
			const key = headerName(name, 'Headers.get');
			const values = this.#list.filter(([entry]) => entry === key).map(([, value]) => value);
			return values.length ? values.join(', ') : null;
		}

		getSetCookie() {
			return this.#list.filter(([entry]) => entry === 'set-cookie').map(([, value]) => value);
		}

		has(name) {
			required(1, arguments.length, 'Headers.has');
			const key = headerName(name, 'Headers.has');
			return this.#list.some(([entry]) => entry === key);
		}

		set(name, value) {
			required(2, arguments.length, 'Headers.set');
			const key = headerName(name, 'Headers.set');
			const text = headerValue(value, key, 'Headers.set');
			this.#check('Headers.set');
			const index = this.#list.findIndex(([entry]) => entry === key);
			if (index < 0) {
				this.#list.push([key, text]);
			} else {
				this.#list = this.#list.filter(([entry], i) => i < index || entry !== key);
				this.#list.splice(index, 0, [key, text]);
			}
		}

		#sorted() {
			const names = [...new Set(this.#list.map(([name]) => name))].sort();
			const result = [];
			for (const name of names) {
				const values = this.#list.filter(([entry]) => entry === name).map(([, value]) => value);
				if (name === 'set-cookie') {
					for (const value of values) {
						result.push([name, value]);
					}
				} else {
					result.push([name, values.join(', ')]);
				}
			}
			return result;
		}

		forEach(callback, thisArg = undefined) {
			if (typeof callback !== 'function') {
				throw new TypeError('Headers.forEach needs a function');
			}
			for (const [name, value] of this.#sorted()) {
				callback.call(thisArg, value, name, this);
			}
		}

		entries() {
			return this.#sorted()[Symbol.iterator]();
		}

		keys() {
			return this.#sorted().map(([name]) => name)[Symbol.iterator]();
		}

		values() {
			return this.#sorted().map(([, value]) => value)[Symbol.iterator]();
		}

		static {
			headersGuard = (headers, guard) => {
				headers.#guard = guard;
			};
			platformBrands.push((value) => #list in value);
		}
	}
	Object.defineProperty(Headers.prototype, Symbol.iterator, {
		value: Headers.prototype.entries,
		writable: true,
		configurable: true,
	});
	tag(Headers, 'Headers');

	const readOnlyHeaders = (headers, plain) => {
		headersGuard(headers, 'immutable');
		if (plain) {
			for (const [name, value] of headers) {
				if (!(name in Headers.prototype) && !Object.hasOwn(headers, name)) {
					Object.defineProperty(headers, name, { value: headers.get(name), enumerable: true });
				}
			}
		}
		return headers;
	};

	const desiredSize = (s) => (s.state === 'errored')
		? null
		: (s.state === 'closed')
		? 0
		: s.hwm - s.queued;
	const finishClose = (s) => {
		if (s.state !== 'readable') {
			return;
		}
		s.state = 'closed';
		const reader = s.reader;
		if (reader) {
			for (const request of reader.requests.splice(0)) {
				request.resolve({ value: undefined, done: true });
			}
			reader.closed.resolve();
		}
	};
	const errorStream = (s, error) => {
		if (s.state !== 'readable') {
			return;
		}
		s.state = 'errored';
		s.error = error;
		s.queue = [];
		s.queued = 0;
		const reader = s.reader;
		if (reader) {
			for (const request of reader.requests.splice(0)) {
				request.reject(error);
			}
			reader.closed.reject(error);
		}
	};
	const shouldPull = (s) => s.state === 'readable'
		&& !s.closeRequested
		&& s.started
		&& s.pull !== null
		&& ((s.reader?.requests.length ?? 0) > 0 || desiredSize(s) > 0);
	const pullIfNeeded = (s) => {
		if (!shouldPull(s)) {
			return;
		} else if (s.pulling) {
			s.pullAgain = true;
			return;
		}
		s.pulling = true;
		let result;
		try {
			result = s.pull(s.controller);
		} catch (error) {
			s.pulling = false;
			errorStream(s, error);
			return;
		}
		Promise.resolve(result).then(() => {
			s.pulling = false;
			if (s.pullAgain) {
				s.pullAgain = false;
				pullIfNeeded(s);
			}
		}, (error) => {
			s.pulling = false;
			errorStream(s, error);
		});
	};
	const enqueueChunk = (s, chunk) => {
		if (s.bytes && !ArrayBuffer.isView(chunk)) {
			throw new TypeError('ReadableStream: a byte stream takes ArrayBuffer views');
		}
		const requests = s.reader?.requests;
		if (requests?.length) {
			requests.shift().resolve({ value: chunk, done: false });
		} else {
			let size;
			try {
				size = Number(s.size(chunk));
				if (!(size >= 0) || size === Infinity) {
					throw new RangeError('ReadableStream: a chunk size is a finite non-negative number');
				}
			} catch (error) {
				errorStream(s, error);
				throw error;
			}
			s.queue.push([chunk, size]);
			s.queued += size;
		}
		pullIfNeeded(s);
	};
	const readChunk = (s) => {
		s.disturbed = true;
		if (s.state === 'closed') {
			return Promise.resolve({ value: undefined, done: true });
		} else if (s.state === 'errored') {
			return Promise.reject(s.error);
		} else if (s.queue.length) {
			const [chunk, size] = s.queue.shift();
			s.queued -= size;
			if (s.closeRequested && !s.queue.length) {
				finishClose(s);
			} else {
				pullIfNeeded(s);
			}
			return Promise.resolve({ value: chunk, done: false });
		}
		const request = deferred();
		s.reader.requests.push(request);
		pullIfNeeded(s);
		return request.promise;
	};
	const cancelStream = (s, reason) => {
		s.disturbed = true;
		if (s.state === 'closed') {
			return Promise.resolve();
		} else if (s.state === 'errored') {
			return Promise.reject(s.error);
		}
		s.queue = [];
		s.queued = 0;
		finishClose(s);
		const cancel = s.cancel;
		s.pull = null;
		s.cancel = null;
		try {
			return Promise.resolve(cancel?.(reason)).then(() => undefined);
		} catch (error) {
			return Promise.reject(error);
		}
	};
	const strategyOf = (strategy, fallback, what) => {
		const hwm = (strategy?.highWaterMark === undefined) ? fallback : Number(strategy.highWaterMark);
		if (Number.isNaN(hwm) || hwm < 0) {
			throw new RangeError(`${what}: highWaterMark is a non-negative number`);
		}
		const size = strategy?.size;
		if (size !== undefined && typeof size !== 'function') {
			throw new TypeError(`${what}: size is a function`);
		}
		return { hwm, size: size ? ((chunk) => size(chunk)) : () => 1 };
	};
	const sourceMethod = (source, name, what) => {
		const method = source?.[name];
		if (method === undefined) {
			return null;
		} else if (typeof method !== 'function') {
			throw new TypeError(`${what}: ${name} is a function`);
		}
		return (...args) => method.apply(source, args);
	};

	class ReadableStreamDefaultController {
		#s;

		constructor(token, s) {
			if (token !== INTERNAL) {
				throw new TypeError('ReadableStreamDefaultController has no constructor');
			}
			this.#s = s;
		}

		get desiredSize() {
			return desiredSize(this.#s);
		}

		get byobRequest() {
			return null;
		}

		close() {
			const s = this.#s;
			if (s.closeRequested || s.state !== 'readable') {
				throw new TypeError('ReadableStream: the stream is already closing or closed');
			}
			s.closeRequested = true;
			if (!s.queue.length) {
				finishClose(s);
			}
		}

		enqueue(chunk) {
			const s = this.#s;
			if (s.closeRequested || s.state !== 'readable') {
				throw new TypeError('ReadableStream: the stream is closing or closed');
			}
			enqueueChunk(s, chunk);
		}

		error(error) {
			errorStream(this.#s, error);
		}
	}
	tag(ReadableStreamDefaultController, 'ReadableStreamDefaultController');

	class ReadableStream {
		#s;

		constructor(source = undefined, strategy = undefined) {
			if (source === null) {
				throw new TypeError('ReadableStream: the source is an object');
			}
			const type = (source?.type === undefined) ? undefined : String(source.type);
			if (type !== undefined && type !== 'bytes') {
				throw new RangeError(`ReadableStream: type is 'bytes' or nothing, not '${type}'`);
			}
			const bytes = (type === 'bytes');
			const { hwm, size } = strategyOf(strategy, bytes ? 0 : 1, 'ReadableStream');
			const s = {
				stream: this,
				state: 'readable',
				queue: [],
				queued: 0,
				error: undefined,
				reader: null,
				disturbed: false,
				closeRequested: false,
				started: false,
				pulling: false,
				pullAgain: false,
				bytes,
				hwm,
				size: bytes ? ((chunk) => chunk.byteLength) : size,
				pull: sourceMethod(source, 'pull', 'ReadableStream'),
				cancel: sourceMethod(source, 'cancel', 'ReadableStream'),
				controller: null,
			};
			const start = sourceMethod(source, 'start', 'ReadableStream');
			this.#s = s;
			s.controller = new ReadableStreamDefaultController(INTERNAL, s);
			Promise.resolve(start?.(s.controller)).then(() => {
				s.started = true;
				pullIfNeeded(s);
			}, (error) => {
				errorStream(s, error);
			});
		}

		get locked() {
			return this.#s.reader !== null;
		}

		cancel(reason = undefined) {
			if (this.#s.reader) {
				return Promise.reject(new TypeError('ReadableStream.cancel: the stream is locked to a reader'));
			}
			return cancelStream(this.#s, reason);
		}

		getReader(options = undefined) {
			const mode = options?.mode;
			if (mode !== undefined) {
				if (String(mode) === 'byob') {
					throw new TypeError('ReadableStream.getReader: byob readers aren\'t supported, use the default reader');
				}
				throw new RangeError(`ReadableStream.getReader: mode is 'byob' or nothing, not '${mode}'`);
			}
			return new ReadableStreamDefaultReader(this);
		}

		pipeTo(destination, options = undefined) {
			if (!isWritable(destination)) {
				return Promise.reject(new TypeError('ReadableStream.pipeTo needs a WritableStream'));
			} else if (this.locked || destination.locked) {
				return Promise.reject(new TypeError('ReadableStream.pipeTo: a stream is locked'));
			}
			let signal;
			try {
				signal = checkSignal(options?.signal, 'ReadableStream.pipeTo');
			} catch (error) {
				return Promise.reject(error);
			}
			const preventClose = Boolean(options?.preventClose);
			const preventAbort = Boolean(options?.preventAbort);
			const preventCancel = Boolean(options?.preventCancel);
			const reader = this.getReader();
			const writer = destination.getWriter();
			return new Promise((resolve, reject) => {
				let finished = false;
				const finish = async (failed, error, action) => {
					if (finished) {
						return;
					}
					finished = true;
					if (signal) {
						unfollowSignal(signal, onAbort);
					}
					try {
						await action?.();
					} catch (problem) {
						if (!failed) {
							failed = true;
							error = problem;
						}
					}
					reader.releaseLock();
					writer.releaseLock();
					if (failed) {
						reject(error);
					} else {
						resolve();
					}
				};
				const onAbort = () => {
					const reason = signalReason(signal);
					finish(true, reason, () => Promise.all([
						preventAbort ? null : writer.abort(reason),
						preventCancel ? null : reader.cancel(reason),
					]));
				};
				if (signal?.aborted) {
					onAbort();
					return;
				} else if (signal) {
					followSignal(signal, onAbort);
				}
				(async () => {
					while (!finished) {
						let result;
						try {
							result = await reader.read();
						} catch (error) {
							return finish(true, error, preventAbort ? null : () => writer.abort(error));
						}
						if (finished) {
							return;
						} else if (result.done) {
							return finish(false, undefined, preventClose ? null : () => writer.close());
						}
						try {
							await writer.write(result.value);
						} catch (error) {
							return finish(true, error, preventCancel ? null : () => reader.cancel(error));
						}
					}
				})();
			});
		}

		pipeThrough(transform, options = undefined) {
			const writable = transform?.writable;
			const readable = transform?.readable;
			if (!isWritable(writable) || !isStream(readable)) {
				throw new TypeError('ReadableStream.pipeThrough needs { writable, readable }');
			} else if (this.locked || writable.locked) {
				throw new TypeError('ReadableStream.pipeThrough: a stream is locked');
			}
			this.pipeTo(writable, options).catch(() => {});
			return readable;
		}

		tee() {
			const reader = this.getReader();
			const controllers = [];
			const canceled = [false, false];
			const reasons = [undefined, undefined];
			const cancelled = deferred();
			let current = null;
			const pull = () => {
				current ??= reader.read().then(({ value, done }) => {
					current = null;
					if (done) {
						controllers.forEach((controller, index) => {
							if (!canceled[index]) {
								controller.close();
							}
						});
						cancelled.resolve();
						return;
					}
					controllers.forEach((controller, index) => {
						if (!canceled[index]) {
							controller.enqueue(value);
						}
					});
				}, (error) => {
					current = null;
					controllers.forEach((controller) => controller.error(error));
					cancelled.resolve();
				});
				return current;
			};
			const branch = (index) => new ReadableStream({
				start(controller) {
					controllers[index] = controller;
				},
				pull,
				cancel(reason) {
					canceled[index] = true;
					reasons[index] = reason;
					if (canceled[1 - index]) {
						cancelled.resolve(reader.cancel(reasons));
					}
					return cancelled.promise;
				},
			}, { highWaterMark: 0 });
			return [branch(0), branch(1)];
		}

		values(options = undefined) {
			const reader = this.getReader();
			const preventCancel = Boolean(options?.preventCancel);
			let done = false;
			return {
				async next() {
					if (done) {
						return { value: undefined, done: true };
					}
					try {
						const result = await reader.read();
						if (result.done) {
							done = true;
							reader.releaseLock();
						}
						return result;
					} catch (error) {
						done = true;
						reader.releaseLock();
						throw error;
					}
				},
				async return(value) {
					if (!done) {
						done = true;
						const cancelled = preventCancel ? null : reader.cancel(value);
						reader.releaseLock();
						await cancelled;
					}
					return { value, done: true };
				},
				[Symbol.asyncIterator]() {
					return this;
				},
			};
		}

		[Symbol.asyncIterator](options = undefined) {
			return this.values(options);
		}

		static from(iterable) {
			const method = iterable?.[Symbol.asyncIterator] ?? iterable?.[Symbol.iterator];
			if (typeof method !== 'function') {
				throw new TypeError('ReadableStream.from needs an iterable or an async iterable');
			}
			const iterator = method.call(iterable);
			return new ReadableStream({
				async pull(controller) {
					const { value, done } = await iterator.next();
					if (done) {
						controller.close();
					} else {
						controller.enqueue(await value);
					}
				},
				async cancel(reason) {
					await iterator.return?.(reason);
				},
			}, { highWaterMark: 0 });
		}

		static {
			isStream = (value) => value !== null && typeof value === 'object' && #s in value;
			streamOf = (stream) => stream.#s;
			platformBrands.push(isStream);
		}
	}
	tag(ReadableStream, 'ReadableStream');

	class ReadableStreamDefaultReader {
		#r;

		constructor(stream) {
			if (!isStream(stream)) {
				throw new TypeError('ReadableStreamDefaultReader needs a ReadableStream');
			}
			const s = streamOf(stream);
			if (s.reader) {
				throw new TypeError('ReadableStream: the stream is locked to another reader');
			}
			const r = { s, requests: [], closed: handled(deferred()) };
			s.reader = r;
			this.#r = r;
			if (s.state === 'closed') {
				r.closed.resolve();
			} else if (s.state === 'errored') {
				r.closed.reject(s.error);
			}
		}

		get closed() {
			return this.#r.closed.promise;
		}

		read() {
			const r = this.#r;
			if (!r.s) {
				return Promise.reject(new TypeError('ReadableStreamDefaultReader: the reader was released'));
			}
			return readChunk(r.s);
		}

		releaseLock() {
			const r = this.#r;
			if (!r.s) {
				return;
			}
			const error = new TypeError('ReadableStreamDefaultReader: the reader was released');
			for (const request of r.requests.splice(0)) {
				request.reject(error);
			}
			if (r.s.state === 'readable') {
				r.closed.reject(error);
			} else {
				r.closed = rejected(error);
			}
			r.s.reader = null;
			r.s = null;
		}

		cancel(reason = undefined) {
			const r = this.#r;
			if (!r.s) {
				return Promise.reject(new TypeError('ReadableStreamDefaultReader: the reader was released'));
			}
			return cancelStream(r.s, reason);
		}
	}
	tag(ReadableStreamDefaultReader, 'ReadableStreamDefaultReader');

	const updateReady = (w) => {
		const k = w.writer;
		if (!k || w.state !== 'writable') {
			return;
		}
		const pressure = !w.closeRequest && w.hwm - w.queued <= 0;
		if (pressure && k.readyDone) {
			k.ready = handled(deferred());
			k.readyDone = false;
		} else if (!pressure && !k.readyDone) {
			k.ready.resolve();
			k.readyDone = true;
		}
	};
	const failWritable = (w, error) => {
		if (w.state === 'errored' || w.state === 'closed') {
			return;
		}
		w.state = 'errored';
		w.error = error;
		for (const item of w.queue.splice(0)) {
			item.request.reject(error);
		}
		w.queued = 0;
		w.closeRequest?.reject(error);
		const k = w.writer;
		if (k) {
			k.closed.reject(error);
			if (k.readyDone) {
				k.ready = rejected(error);
			} else {
				k.ready.reject(error);
			}
			k.readyDone = true;
		}
	};
	const advanceWritable = async (w) => {
		if (!w.started || w.busy || w.state !== 'writable') {
			return;
		}
		const item = w.queue[0];
		if (!item) {
			if (!w.closeRequest) {
				return;
			}
			w.busy = true;
			try {
				await w.close?.();
				if (w.state === 'writable') {
					w.state = 'closed';
					w.closeRequest.resolve();
					w.writer?.closed.resolve();
				}
			} catch (error) {
				failWritable(w, error);
			}
			w.busy = false;
			return;
		}
		w.busy = true;
		try {
			await w.write?.(item.chunk, w.controller);
			if (w.queue[0] === item) {
				w.queue.shift();
				w.queued -= item.size;
				item.request.resolve();
			}
		} catch (error) {
			if (w.queue[0] === item) {
				w.queue.shift();
				w.queued -= item.size;
				item.request.reject(error);
			}
			failWritable(w, error);
		}
		w.busy = false;
		updateReady(w);
		advanceWritable(w);
	};
	const writeChunk = (w, chunk) => {
		if (w.state === 'errored') {
			return Promise.reject(w.error);
		} else if (w.state !== 'writable' || w.closeRequest) {
			return Promise.reject(new TypeError('WritableStream: the stream is closing or closed'));
		}
		let size;
		try {
			size = Number(w.size(chunk));
		} catch (error) {
			failWritable(w, error);
			return Promise.reject(error);
		}
		const request = deferred();
		w.queue.push({ chunk, size, request });
		w.queued += size;
		updateReady(w);
		advanceWritable(w);
		return request.promise;
	};
	const closeWritable = (w) => {
		if (w.state === 'errored') {
			return Promise.reject(w.error);
		} else if (w.state !== 'writable' || w.closeRequest) {
			return Promise.reject(new TypeError('WritableStream: the stream is already closing or closed'));
		}
		w.closeRequest = deferred();
		updateReady(w);
		advanceWritable(w);
		return w.closeRequest.promise;
	};
	const abortWritable = async (w, reason) => {
		if (w.state === 'errored' || w.state === 'closed') {
			return;
		}
		w.abort.abort(reason);
		failWritable(w, reason);
		await w.abortSink?.(reason);
	};

	class WritableStreamDefaultController {
		#w;

		constructor(token, w) {
			if (token !== INTERNAL) {
				throw new TypeError('WritableStreamDefaultController has no constructor');
			}
			this.#w = w;
		}

		get signal() {
			return this.#w.abort.signal;
		}

		error(error = undefined) {
			failWritable(this.#w, error);
		}
	}
	tag(WritableStreamDefaultController, 'WritableStreamDefaultController');

	class WritableStream {
		#w;

		constructor(sink = undefined, strategy = undefined) {
			if (sink === null) {
				throw new TypeError('WritableStream: the sink is an object');
			} else if (sink?.type !== undefined) {
				throw new RangeError('WritableStream: a sink has no type');
			}
			const { hwm, size } = strategyOf(strategy, 1, 'WritableStream');
			const w = {
				state: 'writable',
				error: undefined,
				writer: null,
				queue: [],
				queued: 0,
				busy: false,
				started: false,
				closeRequest: null,
				hwm,
				size,
				write: sourceMethod(sink, 'write', 'WritableStream'),
				close: sourceMethod(sink, 'close', 'WritableStream'),
				abortSink: sourceMethod(sink, 'abort', 'WritableStream'),
				abort: new AbortController(),
				controller: null,
			};
			const start = sourceMethod(sink, 'start', 'WritableStream');
			this.#w = w;
			w.controller = new WritableStreamDefaultController(INTERNAL, w);
			Promise.resolve(start?.(w.controller)).then(() => {
				w.started = true;
				advanceWritable(w);
			}, (error) => {
				failWritable(w, error);
			});
		}

		get locked() {
			return this.#w.writer !== null;
		}

		abort(reason = undefined) {
			if (this.#w.writer) {
				return Promise.reject(new TypeError('WritableStream.abort: the stream is locked to a writer'));
			}
			return abortWritable(this.#w, reason);
		}

		close() {
			if (this.#w.writer) {
				return Promise.reject(new TypeError('WritableStream.close: the stream is locked to a writer'));
			}
			return closeWritable(this.#w);
		}

		getWriter() {
			return new WritableStreamDefaultWriter(this);
		}

		static {
			isWritable = (value) => value !== null && typeof value === 'object' && #w in value;
			writableOf = (stream) => stream.#w;
			platformBrands.push(isWritable);
		}
	}
	tag(WritableStream, 'WritableStream');

	class WritableStreamDefaultWriter {
		#k;

		constructor(stream) {
			if (!isWritable(stream)) {
				throw new TypeError('WritableStreamDefaultWriter needs a WritableStream');
			}
			const w = writableOf(stream);
			if (w.writer) {
				throw new TypeError('WritableStream: the stream is locked to another writer');
			}
			const k = { w, closed: handled(deferred()), ready: handled(deferred()), readyDone: false };
			this.#k = k;
			w.writer = k;
			if (w.state === 'errored') {
				k.closed.reject(w.error);
				k.ready.reject(w.error);
				k.readyDone = true;
			} else if (w.state === 'closed') {
				k.closed.resolve();
				k.ready.resolve();
				k.readyDone = true;
			} else {
				updateReady(w);
			}
		}

		#writable(what) {
			const w = this.#k.w;
			if (!w) {
				throw new TypeError(`WritableStreamDefaultWriter.${what}: the writer was released`);
			}
			return w;
		}

		get closed() {
			return this.#k.closed.promise;
		}

		get ready() {
			return this.#k.ready.promise;
		}

		get desiredSize() {
			const w = this.#writable('desiredSize');
			return (w.state === 'errored') ? null : (w.state === 'closed') ? 0 : w.hwm - w.queued;
		}

		write(chunk = undefined) {
			try {
				return writeChunk(this.#writable('write'), chunk);
			} catch (error) {
				return Promise.reject(error);
			}
		}

		close() {
			try {
				return closeWritable(this.#writable('close'));
			} catch (error) {
				return Promise.reject(error);
			}
		}

		abort(reason = undefined) {
			try {
				return abortWritable(this.#writable('abort'), reason);
			} catch (error) {
				return Promise.reject(error);
			}
		}

		releaseLock() {
			const k = this.#k;
			if (!k.w) {
				return;
			}
			const error = new TypeError('WritableStreamDefaultWriter: the writer was released');
			k.closed = rejected(error);
			k.ready = rejected(error);
			k.readyDone = true;
			k.w.writer = null;
			k.w = null;
		}
	}
	tag(WritableStreamDefaultWriter, 'WritableStreamDefaultWriter');

	class TransformStreamDefaultController {
		#t;

		constructor(token, t) {
			if (token !== INTERNAL) {
				throw new TypeError('TransformStreamDefaultController has no constructor');
			}
			this.#t = t;
		}

		get desiredSize() {
			return this.#t.readable.desiredSize;
		}

		enqueue(chunk = undefined) {
			this.#t.readable.enqueue(chunk);
		}

		error(reason = undefined) {
			this.#t.fail(reason);
		}

		terminate() {
			this.#t.terminate();
		}
	}
	tag(TransformStreamDefaultController, 'TransformStreamDefaultController');

	class TransformStream {
		#readable;
		#writable;

		constructor(transformer = undefined, writableStrategy = undefined, readableStrategy = undefined) {
			if (transformer?.readableType !== undefined || transformer?.writableType !== undefined) {
				throw new RangeError('TransformStream: a transformer has no readableType or writableType');
			}
			const transform = sourceMethod(transformer, 'transform', 'TransformStream');
			const flush = sourceMethod(transformer, 'flush', 'TransformStream');
			const cancel = sourceMethod(transformer, 'cancel', 'TransformStream');
			const start = sourceMethod(transformer, 'start', 'TransformStream');
			const t = { readable: null, fail: null, terminate: null, terminated: false };
			this.#readable = new ReadableStream({
				start(controller) {
					t.readable = controller;
				},
				cancel: (reason) => {
					failWritable(writableOf(this.#writable), reason);
					return cancel?.(reason);
				},
			}, readableStrategy ?? { highWaterMark: 0 });
			t.fail = (reason) => {
				t.readable.error(reason);
				failWritable(writableOf(this.#writable), reason);
			};
			t.terminate = () => {
				if (!t.terminated) {
					t.terminated = true;
					try {
						t.readable.close();
					} catch {
					}
					failWritable(writableOf(this.#writable), new TypeError('TransformStream: the stream was terminated'));
				}
			};
			const controller = new TransformStreamDefaultController(INTERNAL, t);
			this.#writable = new WritableStream({
				start: () => start?.(controller),
				write: (chunk) => transform ? transform(chunk, controller) : controller.enqueue(chunk),
				close: async () => {
					await flush?.(controller);
					if (!t.terminated) {
						t.readable.close();
					}
				},
				abort: async (reason) => {
					t.readable.error(reason);
					await cancel?.(reason);
				},
			}, writableStrategy);
		}

		get readable() {
			return this.#readable;
		}

		get writable() {
			return this.#writable;
		}
	}
	tag(TransformStream, 'TransformStream');

	class TextDecoderStream {
		#decoder;
		#transform;

		constructor(label = 'utf-8', options = undefined) {
			const decoder = new TextDecoder(label, options);
			this.#decoder = decoder;
			this.#transform = new TransformStream({
				transform(chunk, controller) {
					if (!isBytesSource(chunk)) {
						throw new TypeError('TextDecoderStream takes ArrayBuffers and their views');
					}
					const text = decoder.decode(chunk, { stream: true });
					if (text) {
						controller.enqueue(text);
					}
				},
				flush(controller) {
					const text = decoder.decode();
					if (text) {
						controller.enqueue(text);
					}
				},
			});
		}

		get encoding() {
			return this.#decoder.encoding;
		}

		get fatal() {
			return this.#decoder.fatal;
		}

		get ignoreBOM() {
			return this.#decoder.ignoreBOM;
		}

		get readable() {
			return this.#transform.readable;
		}

		get writable() {
			return this.#transform.writable;
		}
	}
	tag(TextDecoderStream, 'TextDecoderStream');

	class TextEncoderStream {
		#transform;

		constructor() {
			let pending = '';
			this.#transform = new TransformStream({
				transform(chunk, controller) {
					let text = pending + String(chunk);
					pending = '';
					const last = text.charCodeAt(text.length - 1);
					if (last >= 0xd800 && last <= 0xdbff) {
						pending = text.slice(-1);
						text = text.slice(0, -1);
					}
					if (text) {
						controller.enqueue(encodeText(text));
					}
				},
				flush(controller) {
					if (pending) {
						controller.enqueue(encodeText(pending));
					}
				},
			});
		}

		get encoding() {
			return 'utf-8';
		}

		get readable() {
			return this.#transform.readable;
		}

		get writable() {
			return this.#transform.writable;
		}
	}
	tag(TextEncoderStream, 'TextEncoderStream');

	class CountQueuingStrategy {
		#hwm;

		constructor(init) {
			this.#hwm = Number(init?.highWaterMark);
		}

		get highWaterMark() {
			return this.#hwm;
		}

		get size() {
			return () => 1;
		}
	}
	tag(CountQueuingStrategy, 'CountQueuingStrategy');

	class ByteLengthQueuingStrategy {
		#hwm;

		constructor(init) {
			this.#hwm = Number(init?.highWaterMark);
		}

		get highWaterMark() {
			return this.#hwm;
		}

		get size() {
			return (chunk) => chunk.byteLength;
		}
	}
	tag(ByteLengthQueuingStrategy, 'ByteLengthQueuingStrategy');

	const bytesStream = (bytes) => new ReadableStream({
		pull(controller) {
			if (bytes.length) {
				controller.enqueue(bytes.slice());
			}
			controller.close();
		},
	}, { highWaterMark: 0 });

	const nativeDone = (native) => {
		if (native.finished) {
			return;
		}
		native.finished = true;
		if (native.signal && native.onAbort) {
			unfollowSignal(native.signal, native.onAbort);
		}
	};
	const nativeStream = (native) => new ReadableStream({
		start(controller) {
			native.controller = controller;
			if (native.aborted) {
				controller.error(native.reason);
			}
		},
		pull(controller) {
			return native.natives.fetchRead(native.id, false).then((chunk) => {
				if (native.aborted) {
					return;
				} else if (chunk === null) {
					nativeDone(native);
					controller.close();
				} else {
					controller.enqueue(chunk);
				}
			}, (error) => {
				if (!native.aborted) {
					nativeDone(native);
					controller.error(error);
				}
			});
		},
		cancel() {
			nativeDone(native);
			native.natives.fetchCancel(native.id);
		},
	}, { highWaterMark: 0 });
	const nativeAll = (native) => {
		if (native.aborted) {
			return Promise.reject(native.reason);
		}
		const pending = deferred();
		native.pending = pending;
		native.natives.fetchRead(native.id, true).then((bytes) => {
			nativeDone(native);
			pending.resolve(bytes);
		}, (error) => {
			nativeDone(native);
			pending.reject(error);
		});
		return pending.promise;
	};

	const NULL_BODY_STATUS = [101, 103, 204, 205, 304];
	const extractBody = (value, what) => {
		if (typeof value === 'string') {
			return { bytes: encodeText(value), type: 'text/plain;charset=UTF-8' };
		} else if (value instanceof URLSearchParams) {
			return { bytes: encodeText(value.toString()), type: 'application/x-www-form-urlencoded;charset=UTF-8' };
		} else if (isForm(value)) {
			return encodeForm(value);
		} else if (isBlob(value)) {
			return { bytes: blobBytes(value), type: value.type || null };
		} else if (isBytesSource(value)) {
			return { bytes: copyBytes(value), type: null };
		} else if (isStream(value)) {
			if (value.locked || streamOf(value).disturbed) {
				throw new TypeError(`${what}: the body stream is locked or already read`);
			}
			return { stream: value, type: null };
		}
		return { bytes: encodeText(value), type: 'text/plain;charset=UTF-8' };
	};
	const makeBody = (extracted) => extracted
		? { bytes: extracted.bytes ?? null, stream: extracted.stream ?? null, native: null, used: false }
		: null;
	const bodyStream = (body) => {
		if (!body) {
			return null;
		} else if (!body.stream) {
			body.stream = body.reading
				? new ReadableStream({
					async pull(controller) {
						const bytes = await body.reading;
						if (bytes.length) {
							controller.enqueue(bytes.slice());
						}
						controller.close();
					},
				}, { highWaterMark: 0 })
				: body.native
				? nativeStream(body.native)
				: bytesStream(body.bytes);
		}
		return body.stream;
	};
	const bodyUsed = (body) => Boolean(body && (body.used || (body.stream && streamOf(body.stream).disturbed)));
	const consumeBody = async (body, what) => {
		if (!body) {
			return new Uint8Array(0);
		} else if (body.reading) {
			return (await body.reading).slice();
		} else if (bodyUsed(body)) {
			throw new TypeError(`${what}: the body was already read`);
		} else if (body.stream?.locked) {
			throw new TypeError(`${what}: the body is locked to a reader`);
		}
		body.used = true;
		if (!body.stream && body.native) {
			body.reading = nativeAll(body.native);
			return (await body.reading).slice();
		} else if (!body.stream) {
			return body.bytes.slice();
		}
		const reader = body.stream.getReader();
		const chunks = [];
		let total = 0;
		while (true) {
			const { value, done } = await reader.read();
			if (done) {
				break;
			} else if (!ArrayBuffer.isView(value)) {
				reader.cancel(new TypeError('not bytes'));
				throw new TypeError(`${what}: the body stream gave a chunk that isn't bytes`);
			}
			chunks.push(viewOf(value));
			total += value.byteLength;
		}
		const result = new Uint8Array(total);
		let offset = 0;
		for (const chunk of chunks) {
			result.set(chunk, offset);
			offset += chunk.length;
		}
		return result;
	};
	const cloneBody = (body) => {
		if (!body) {
			return null;
		} else if (!body.stream && !body.native) {
			return { bytes: body.bytes, stream: null, native: null, used: false };
		}
		const [first, second] = bodyStream(body).tee();
		body.stream = first;
		return { bytes: null, stream: second, native: null, used: false };
	};
	const bodyMethods = (prototype, recordOf, what) => {
		const methods = {
			async arrayBuffer() {
				return bufferOf(await consumeBody(recordOf(this).body, `${what}.arrayBuffer`));
			},
			async blob() {
				const record = recordOf(this);
				const bytes = await consumeBody(record.body, `${what}.blob`);
				return new Blob([bytes], { type: record.headers.get('content-type') ?? '' });
			},
			async bytes() {
				return consumeBody(recordOf(this).body, `${what}.bytes`);
			},
			async formData() {
				const record = recordOf(this);
				return parseFormData(await consumeBody(record.body, `${what}.formData`), record.headers.get('content-type'));
			},
			async json() {
				return JSON.parse(decodeText(await consumeBody(recordOf(this).body, `${what}.json`)));
			},
			async text() {
				return decodeText(await consumeBody(recordOf(this).body, `${what}.text`));
			},
		};
		for (const [name, method] of Object.entries(methods)) {
			Object.defineProperty(prototype, name, { value: method, writable: true, configurable: true });
		}
		for (const [name, get] of Object.entries({
			body() {
				return bodyStream(recordOf(this).body);
			},
			bodyUsed() {
				return bodyUsed(recordOf(this).body);
			},
		})) {
			Object.defineProperty(prototype, name, { get, configurable: true });
		}
	};

	const DEFAULT_TIMEOUT = 30 * 1000;
	const DEFAULT_MAX_SIZE = 16 * 1024 * 1024;
	const METHOD = /^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$/;
	const limitOf = (value, fallback, name, unit) => {
		if (value === undefined) {
			return fallback;
		}
		const number = (typeof value === 'number') ? value : NaN;
		if (!(number >= 0) || !Number.isFinite(number)) {
			throw new TypeError(`fetch: ${name} is a number of ${unit}, 0 for no limit`);
		}
		return number;
	};
	let neverAborted = null;

	class Request {
		#q;

		constructor(input, init = undefined) {
			if (input === INTERNAL) {
				this.#q = init;
				return;
			}
			required(1, arguments.length, 'Request');
			const base = (input !== null && typeof input === 'object' && #q in input) ? input.#q : null;
			let url;
			if (base) {
				url = base.url;
			} else {
				const text = (input instanceof URL) ? input.href : toUSV(input);
				try {
					url = new URL(text).href;
				} catch (error) {
					if (!(error instanceof TypeError)) {
						throw error;
					}
					throw new TypeError(`fetch: '${text}' is not an absolute url`);
				}
			}
			const method = (init?.method === undefined) ? (base?.method ?? 'GET') : String(init.method);
			if (!METHOD.test(method)) {
				throw new TypeError(`fetch: '${method}' is not a valid method`);
			}
			const upper = method.toUpperCase();
			if (upper === 'CONNECT' || upper === 'TRACE' || upper === 'TRACK') {
				throw new TypeError(`fetch: the ${upper} method is forbidden`);
			}
			const headers = new Headers((init?.headers === undefined) ? base?.headers : init.headers);
			const signal = (init?.signal === undefined) ? (base?.signal ?? null) : checkSignal(init.signal, 'fetch');
			const redirect = (init?.redirect === undefined) ? (base?.redirect ?? 'follow') : String(init.redirect);
			if (redirect !== 'follow' && redirect !== 'error' && redirect !== 'manual') {
				throw new TypeError(`fetch: redirect is 'follow', 'error' or 'manual', not '${redirect}'`);
			}
			const timeout = limitOf(init?.timeout, base?.timeout ?? DEFAULT_TIMEOUT, 'timeout', 'milliseconds');
			const maxSize = limitOf(init?.maxSize, base?.maxSize ?? DEFAULT_MAX_SIZE, 'maxSize', 'bytes');
			let body = null;
			if (init?.body !== undefined && init.body !== null) {
				if (upper === 'GET' || upper === 'HEAD') {
					throw new TypeError(`fetch: a ${upper} request has no body`);
				}
				const extracted = extractBody(init.body, 'fetch');
				if (extracted.type && !headers.has('content-type')) {
					headers.append('content-type', extracted.type);
				}
				body = makeBody(extracted);
			} else if (base?.body && init?.body === undefined) {
				if (bodyUsed(base.body)) {
					throw new TypeError('fetch: the request body was already read');
				} else if (upper === 'GET' || upper === 'HEAD') {
					throw new TypeError(`fetch: a ${upper} request has no body`);
				}
				body = { ...base.body, used: false };
				base.body.used = true;
			}
			this.#q = { url, method: upper, headers, signal, redirect, timeout, maxSize, body };
		}

		get url() {
			return this.#q.url;
		}

		get method() {
			return this.#q.method;
		}

		get headers() {
			return this.#q.headers;
		}

		get signal() {
			return this.#q.signal ?? (neverAborted ??= new AbortController().signal);
		}

		get redirect() {
			return this.#q.redirect;
		}

		get cache() {
			return 'default';
		}

		get credentials() {
			return 'same-origin';
		}

		get destination() {
			return '';
		}

		get integrity() {
			return '';
		}

		get keepalive() {
			return false;
		}

		get mode() {
			return 'cors';
		}

		get referrer() {
			return 'about:client';
		}

		get referrerPolicy() {
			return '';
		}

		get duplex() {
			return 'half';
		}

		clone() {
			const q = this.#q;
			if (bodyUsed(q.body)) {
				throw new TypeError('Request.clone: the body was already read');
			}
			return new Request(INTERNAL, { ...q, headers: new Headers(q.headers), body: cloneBody(q.body) });
		}

		static {
			isRequest = (value) => value !== null && typeof value === 'object' && #q in value;
			requestRecord = (request) => request.#q;
			platformBrands.push(isRequest);
		}
	}
	bodyMethods(Request.prototype, (self) => requestRecord(self), 'Request');
	tag(Request, 'Request');

	let responseRecord;

	class Response {
		#r;

		constructor(body = null, init = undefined) {
			if (body === INTERNAL) {
				this.#r = init;
				return;
			}
			const status = (init?.status === undefined) ? 200 : Number(init.status);
			if (!Number.isInteger(status) || status < 200 || status > 599) {
				throw new RangeError(`Response: the status is 200-599, not ${init?.status}`);
			}
			const statusText = (init?.statusText === undefined) ? '' : String(init.statusText);
			if (/[\r\n]|[^\x00-\xff]/.test(statusText)) {
				throw new TypeError('Response: statusText has a line break or a non-latin1 character');
			}
			const headers = new Headers(init?.headers);
			let extracted = null;
			if (body !== null && body !== undefined) {
				if (NULL_BODY_STATUS.includes(status)) {
					throw new TypeError(`Response: a ${status} response has no body`);
				}
				extracted = extractBody(body, 'Response');
				if (extracted.type && !headers.has('content-type')) {
					headers.append('content-type', extracted.type);
				}
			}
			this.#r = {
				type: 'default',
				url: '',
				redirected: false,
				status,
				statusText,
				headers,
				body: makeBody(extracted),
			};
		}

		static error() {
			return new Response(INTERNAL, {
				type: 'error',
				url: '',
				redirected: false,
				status: 0,
				statusText: '',
				headers: readOnlyHeaders(new Headers(), false),
				body: null,
			});
		}

		static redirect(url, status = 302) {
			const target = new URL(url).href;
			const code = Number(status);
			if (![301, 302, 303, 307, 308].includes(code)) {
				throw new RangeError(`Response.redirect: the status is 301, 302, 303, 307 or 308, not ${status}`);
			}
			return new Response(INTERNAL, {
				type: 'default',
				url: '',
				redirected: false,
				status: code,
				statusText: '',
				headers: readOnlyHeaders(new Headers({ location: target }), false),
				body: null,
			});
		}

		static json(data, init = undefined) {
			const text = JSON.stringify(data);
			if (text === undefined) {
				throw new TypeError('Response.json: this value has no JSON form');
			}
			const headers = new Headers(init?.headers);
			if (!headers.has('content-type')) {
				headers.set('content-type', 'application/json');
			}
			return new Response(text, { status: init?.status, statusText: init?.statusText, headers });
		}

		get type() {
			return this.#r.type;
		}

		get url() {
			return this.#r.url;
		}

		get redirected() {
			return this.#r.redirected;
		}

		get status() {
			return this.#r.status;
		}

		get ok() {
			return this.#r.status >= 200 && this.#r.status <= 299;
		}

		get statusText() {
			return this.#r.statusText;
		}

		get headers() {
			return this.#r.headers;
		}

		clone() {
			const r = this.#r;
			if (bodyUsed(r.body)) {
				throw new TypeError('Response.clone: the body was already read');
			}
			const headers = new Headers(r.headers);
			return new Response(INTERNAL, {
				...r,
				headers: r.fetched ? readOnlyHeaders(headers, true) : headers,
				body: cloneBody(r.body),
			});
		}

		static {
			responseRecord = (response) => response.#r;
			platformBrands.push((value) => #r in value);
		}
	}
	bodyMethods(Response.prototype, (self) => responseRecord(self), 'Response');
	tag(Response, 'Response');

	const makeFetch = (natives) => {
		const registry = (typeof FinalizationRegistry === 'function')
			? new FinalizationRegistry((id) => natives.fetchCancel(id))
			: null;
		return async function fetch(input, init = undefined) {
			const request = new Request(input, init);
			const q = requestRecord(request);
			const signal = q.signal;
			if (signal?.aborted) {
				throw signalReason(signal);
			}
			const payload = q.body ? await consumeBody(q.body, 'fetch') : undefined;
			if (signal?.aborted) {
				throw signalReason(signal);
			}
			const started = natives.fetchStart(q.url, q.method, [...q.headers], payload, q.timeout, q.maxSize, q.redirect);
			const native = {
				id: started.id,
				natives,
				signal,
				handle: {},
				aborted: false,
				reason: undefined,
				finished: false,
				controller: null,
				pending: null,
				onAbort: null,
			};
			let headFailed = null;
			if (signal) {
				const id = started.id;
				const weak = new WeakRef(native);
				native.onAbort = () => {
					const reason = signalReason(signal);
					natives.fetchCancel(id);
					headFailed?.(reason);
					const alive = weak.deref();
					if (alive) {
						alive.aborted = true;
						alive.reason = reason;
						alive.controller?.error(reason);
						alive.pending?.reject(reason);
						nativeDone(alive);
					}
				};
				followSignal(signal, native.onAbort);
			}
			let head;
			try {
				head = await new Promise((resolve, reject) => {
					headFailed = reject;
					started.head.then(resolve, reject);
				});
			} catch (error) {
				nativeDone(native);
				throw error;
			} finally {
				headFailed = null;
			}
			const headers = new Headers();
			for (const [name, value] of head.headers) {
				try {
					headers.append(name, value);
				} catch {
				}
			}
			const empty = (q.method === 'HEAD') || NULL_BODY_STATUS.includes(head.status);
			if (empty) {
				nativeDone(native);
				natives.fetchCancel(native.id);
			} else {
				registry?.register(native.handle, native.id);
			}
			return new Response(INTERNAL, {
				type: 'default',
				fetched: true,
				url: head.url,
				redirected: head.redirected,
				status: head.status,
				statusText: head.statusText,
				headers: readOnlyHeaders(headers, true),
				body: empty ? null : { bytes: null, stream: null, native, used: false },
			});
		};
	};

	const getter = (prototype, name) => Object.getOwnPropertyDescriptor(prototype, name).get;
	const brand = (method, value, ...args) => {
		try {
			method.call(value, ...args);
			return true;
		} catch {
			return false;
		}
	};
	const TypedArray = Object.getPrototypeOf(Uint8Array);
	const typedArrayTag = getter(TypedArray.prototype, Symbol.toStringTag);
	const typedArrayBuffer = getter(TypedArray.prototype, 'buffer');
	const typedArrayOffset = getter(TypedArray.prototype, 'byteOffset');
	const typedArrayLength = getter(TypedArray.prototype, 'length');
	const typedArrays = new Map([
		'Int8Array', 'Uint8Array', 'Uint8ClampedArray', 'Int16Array', 'Uint16Array',
		'Int32Array', 'Uint32Array', 'Float16Array', 'Float32Array', 'Float64Array',
		'BigInt64Array', 'BigUint64Array',
	].filter((name) => typeof globalThis[name] === 'function').map((name) => [name, globalThis[name]]));
	const dataViewBuffer = getter(DataView.prototype, 'buffer');
	const dataViewOffset = getter(DataView.prototype, 'byteOffset');
	const dataViewLength = getter(DataView.prototype, 'byteLength');
	const bufferLength = getter(ArrayBuffer.prototype, 'byteLength');
	const sharedBufferLength = (typeof SharedArrayBuffer === 'function')
		? getter(SharedArrayBuffer.prototype, 'byteLength')
		: null;
	const domExceptionName = getter(DOMException.prototype, 'name');
	const regExpSource = getter(RegExp.prototype, 'source');
	const regExpFlags = getter(RegExp.prototype, 'flags');
	const mapSize = getter(Map.prototype, 'size');
	const setSize = getter(Set.prototype, 'size');
	const GeneratorPrototype = Object.getPrototypeOf(function* () {}.prototype);
	const AsyncGeneratorPrototype = Object.getPrototypeOf(async function* () {}.prototype);
	const ERRORS = new Map([Error, EvalError, RangeError, ReferenceError, SyntaxError, TypeError, URIError]
		.map((constructor) => [constructor.name, constructor]));
	const isError = Error.isError ?? ((value) => value instanceof Error);
	const isArrayBuffer = (value) => brand(bufferLength, value);
	const dataCloneError = (message) => new DOMException(`structuredClone: ${message}`, 'DataCloneError');
	const copyBuffer = (buffer) => {
		if (buffer.detached) {
			throw dataCloneError('a detached ArrayBuffer can\'t be cloned');
		} else if (!buffer.resizable) {
			return buffer.slice(0);
		}
		const result = new ArrayBuffer(buffer.byteLength, { maxByteLength: buffer.maxByteLength });
		new Uint8Array(result).set(new Uint8Array(buffer));
		return result;
	};
	const uncloneable = (value) => {
		if (value instanceof Promise) {
			return 'a Promise';
		} else if (brand(WeakMap.prototype.has, value, {})) {
			return 'a WeakMap';
		} else if (brand(WeakSet.prototype.has, value, {})) {
			return 'a WeakSet';
		} else if (typeof WeakRef === 'function' && brand(WeakRef.prototype.deref, value)) {
			return 'a WeakRef';
		} else if (typeof FinalizationRegistry === 'function' && brand(FinalizationRegistry.prototype.unregister, value, {})) {
			return 'a FinalizationRegistry';
		} else if (GeneratorPrototype.isPrototypeOf(value) || AsyncGeneratorPrototype.isPrototypeOf(value)) {
			return 'a generator';
		} else if (brand(Symbol.prototype.valueOf, value)) {
			return 'a Symbol object';
		} else if (platformBrands.some((check) => check(value))) {
			return `a ${value[Symbol.toStringTag] ?? 'platform object'}`;
		}
		return null;
	};

	const structuredClone = function structuredClone(value, options) {
		required(1, arguments.length, 'structuredClone');
		let transfer = [];
		if (options !== undefined && options !== null) {
			if (typeof options !== 'object') {
				throw new TypeError('structuredClone: options must be an object');
			} else if (options.transfer !== undefined) {
				transfer = Array.from(options.transfer);
			}
		}
		const memory = new Map();
		for (const item of transfer) {
			if (!isArrayBuffer(item)) {
				throw dataCloneError('only ArrayBuffers can be transferred');
			} else if (memory.has(item)) {
				throw dataCloneError('an ArrayBuffer is in the transfer list twice');
			} else if (item.detached) {
				throw dataCloneError('a detached ArrayBuffer can\'t be transferred');
			}
			memory.set(item, copyBuffer(item));
		}
		const clone = (input) => {
			switch (typeof input) {
			case 'undefined':
			case 'boolean':
			case 'number':
			case 'string':
			case 'bigint':
				return input;
			case 'symbol':
				throw dataCloneError(`${String(input)} can't be cloned`);
			case 'function':
				throw dataCloneError(`function ${input.name || '(anonymous)'} can't be cloned`);
			}
			if (input === null) {
				return null;
			}
			const known = memory.get(input);
			if (known !== undefined) {
				return known;
			}
			const remember = (output) => {
				memory.set(input, output);
				return output;
			};
			if (brand(Boolean.prototype.valueOf, input)) {
				return remember(Object(Boolean.prototype.valueOf.call(input)));
			} else if (brand(Number.prototype.valueOf, input)) {
				return remember(Object(Number.prototype.valueOf.call(input)));
			} else if (brand(BigInt.prototype.valueOf, input)) {
				return remember(Object(BigInt.prototype.valueOf.call(input)));
			} else if (brand(String.prototype.valueOf, input)) {
				return remember(Object(String.prototype.valueOf.call(input)));
			} else if (brand(Date.prototype.getTime, input)) {
				return remember(new Date(Date.prototype.getTime.call(input)));
			} else if (input !== RegExp.prototype && brand(regExpSource, input)) {
				return remember(new RegExp(regExpSource.call(input), regExpFlags.call(input)));
			} else if (isArrayBuffer(input)) {
				return remember(copyBuffer(input));
			} else if (sharedBufferLength && brand(sharedBufferLength, input)) {
				throw dataCloneError('a SharedArrayBuffer can\'t be cloned');
			}
			const typedName = typedArrayTag.call(input);
			if (typedName !== undefined) {
				const buffer = clone(typedArrayBuffer.call(input));
				const constructor = typedArrays.get(typedName);
				return remember(new constructor(buffer, typedArrayOffset.call(input), typedArrayLength.call(input)));
			} else if (brand(dataViewBuffer, input)) {
				const buffer = clone(dataViewBuffer.call(input));
				let offset = 0;
				let length = 0;
				try {
					offset = dataViewOffset.call(input);
					length = dataViewLength.call(input);
				} catch {
					throw dataCloneError('an out-of-bounds DataView can\'t be cloned');
				}
				return remember(new DataView(buffer, offset, length));
			} else if (brand(mapSize, input)) {
				const output = remember(new Map());
				for (const [key, item] of [...Map.prototype.entries.call(input)]) {
					output.set(clone(key), clone(item));
				}
				return output;
			} else if (brand(setSize, input)) {
				const output = remember(new Set());
				for (const item of [...Set.prototype.values.call(input)]) {
					output.add(clone(item));
				}
				return output;
			} else if (brand(domExceptionName, input)) {
				return remember(new DOMException(input.message, domExceptionName.call(input)));
			} else if (isError(input)) {
				const name = input.name;
				const constructor = ERRORS.get(name) ?? Error;
				const descriptor = Object.getOwnPropertyDescriptor(input, 'message');
				const message = (descriptor && 'value' in descriptor) ? String(descriptor.value) : undefined;
				const output = remember((message === undefined) ? new constructor() : new constructor(message));
				const stack = input.stack;
				if (typeof stack === 'string') {
					Object.defineProperty(output, 'stack', { value: stack, writable: true, configurable: true });
				}
				if (Object.hasOwn(input, 'cause')) {
					Object.defineProperty(output, 'cause', { value: clone(input.cause), writable: true, configurable: true });
				}
				return output;
			} else if (Array.isArray(input)) {
				const output = remember(new Array(input.length));
				copyProperties(input, output);
				return output;
			}
			const reason = uncloneable(input);
			if (reason) {
				throw dataCloneError(`${reason} can't be cloned`);
			}
			const output = remember({});
			copyProperties(input, output);
			return output;
		};
		const copyProperties = (input, output) => {
			for (const key of Object.keys(input)) {
				Object.defineProperty(output, key, {
					value: clone(input[key]),
					writable: true,
					enumerable: true,
					configurable: true,
				});
			}
		};
		const result = clone(value);
		for (const item of transfer) {
			item.transfer();
		}
		return result;
	};

	define('URL', URL);
	define('URLSearchParams', URLSearchParams);
	define('Event', Event);
	define('CustomEvent', CustomEvent);
	define('EventTarget', EventTarget);
	define('AbortSignal', AbortSignal);
	define('AbortController', AbortController);
	define('reportError', reportError);
	define('structuredClone', structuredClone);
	for (const constructor of [
		Blob,
		File,
		FormData,
		Headers,
		Request,
		Response,
		ReadableStream,
		ReadableStreamDefaultReader,
		ReadableStreamDefaultController,
		WritableStream,
		WritableStreamDefaultWriter,
		WritableStreamDefaultController,
		TransformStream,
		TransformStreamDefaultController,
		TextDecoderStream,
		TextEncoderStream,
		CountQueuingStrategy,
		ByteLengthQueuingStrategy,
	]) {
		define(constructor.name, constructor);
	}

	globalThis.__teleExtensions.push({
		name: 'web',
		globals(natives) {
			define('fetch', makeFetch(natives));
		},
	});
})();
