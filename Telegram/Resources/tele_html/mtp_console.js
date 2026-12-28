(function () {
'use strict';

const kSchema = 'https://schema.jppgr.am/';
const kStringLimit = 300;
const kBytesLimit = 64;
const kExpandDepth = 3;
const kVectorOpenLimit = 40;
const kPopupLimit = 12;
const kJsonWidth = 80;
const kPeerTypes = new Set(['InputPeer', 'InputUser', 'InputChannel', 'InputNotifyPeer', 'InputDialogPeer']);
const kNumericTypes = new Set(['int', 'long', 'double', 'int128', 'int256']);
const kNumber = /^[+-]?(?:0[xX][0-9a-fA-F]+|(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)$/;
const kIdentStart = /[A-Za-z_]/;
const kIdentChar = /[A-Za-z0-9_]/;
const kNameChar = /[A-Za-z0-9_.]/;
const kName = /^[A-Za-z_][A-Za-z0-9_.]*$/;

const schema = {
	loaded: false,
	layer: 0,
	methods: new Map(),
	ctors: new Map(),
	byType: new Map(),
	dangerous: new Set(),
	methodList: [],
};

function loadSchema(data) {
	const toCombinator = function (entry, method) {
		return {
			name: entry[0],
			type: entry[1],
			method: method,
			params: (entry[2] || []).map(function (param) {
				return { name: param[0], type: param[1], flag: param[2] || '' };
			}),
		};
	};
	schema.methods = new Map();
	schema.ctors = new Map();
	schema.byType = new Map();
	schema.layer = data.layer || 0;
	schema.dangerous = new Set(data.dangerous || []);
	for (const entry of data.methods || []) {
		schema.methods.set(entry[0], toCombinator(entry, true));
	}
	for (const entry of data.constructors || []) {
		const ctor = toCombinator(entry, false);
		schema.ctors.set(ctor.name, ctor);
		if (!schema.byType.has(ctor.type)) {
			schema.byType.set(ctor.type, []);
		}
		schema.byType.get(ctor.type).push(ctor);
	}
	schema.methodList = Array.from(schema.methods.values());
	schema.loaded = true;
}

function isKnown(name) {
	return schema.ctors.has(name) || schema.methods.has(name);
}

function combinatorOf(name, method) {
	if (method) {
		return schema.methods.get(name) || null;
	}
	return schema.ctors.get(name) || schema.methods.get(name) || null;
}

function paramOf(combinator, key) {
	if (!combinator) {
		return null;
	}
	for (const param of combinator.params) {
		if (param.name === key) {
			return param;
		}
	}
	return null;
}

function visibleParams(combinator) {
	return combinator ? combinator.params.filter(function (param) {
		return param.type !== '#';
	}) : [];
}

function vectorElement(type) {
	const match = /^[Vv]ector<(.+)>$/.exec(type || '');
	return match ? match[1] : '';
}

function paramText(param) {
	return param.name + ':' + (param.flag ? param.flag + '?' : '') + param.type;
}

function signature(combinator) {
	const params = visibleParams(combinator).map(paramText);
	return combinator.name + (params.length ? ' ' + params.join(' ') : '') + ' = ' + combinator.type;
}

function isSpace(c) {
	return c === ' ' || c === '\t' || c === '\n' || c === '\r' || c === '\f' || c === '\v' || c === '\u00a0';
}

function isStop(c) {
	return c === undefined || isSpace(c) || c === ',' || c === '[' || c === ']' || c === '{' || c === '}'
		|| c === '(' || c === ')' || c === '"' || c === '\'';
}

function commentAt(text, at) {
	return text[at] === '/' && (text[at + 1] === '/' || text[at + 1] === '*');
}

function wordEndsAt(text, at) {
	return isStop(text[at]) || (commentAt(text, at) && text[at - 1] !== ':');
}

function commentEnd(text, at) {
	if (text[at + 1] === '/') {
		const newline = text.indexOf('\n', at);
		return (newline < 0) ? text.length : newline;
	}
	const close = text.indexOf('*/', at + 2);
	return (close < 0) ? -1 : close + 2;
}

function numberText(word) {
	return word.replace(/^\+/, '');
}

function bigIntText(word) {
	const match = /^([+-]?)(\d+)n$/.exec(word);
	return match ? (match[1] === '-' ? '-' : '') + match[2] : null;
}

function isWordText(text) {
	if (!text || text[0] === ':' || text === 'true' || text === 'false' || text === 'null'
		|| kNumber.test(text) || isKnown(text)) {
		return false;
	}
	for (const c of text) {
		if (isStop(c)) {
			return false;
		}
	}
	return true;
}

function skipBlank(text, at) {
	while (at < text.length) {
		if (isSpace(text[at])) {
			++at;
		} else if (commentAt(text, at)) {
			const till = commentEnd(text, at);
			if (till < 0) {
				return text.length;
			}
			at = till;
		} else {
			break;
		}
	}
	return at;
}

function looksLikeJson(text) {
	let at = skipBlank(text, 0);
	if (text[at] !== '{') {
		return false;
	}
	at = skipBlank(text, at + 1);
	const c = text[at];
	if (c === '"' || c === '\'') {
		const close = text.indexOf(c, at + 1);
		if (close < 0) {
			return false;
		}
		at = close + 1;
	} else if (c !== undefined && kIdentStart.test(c)) {
		while (at < text.length && kIdentChar.test(text[at])) {
			++at;
		}
	} else {
		return false;
	}
	return text[skipBlank(text, at)] === ':';
}

function ParseError(pos, message, found) {
	this.parse = true;
	this.pos = pos;
	this.message = message;
	this.found = found;
}

function makeParser(text) {
	const p = { pos: 0 };
	const peek = function () {
		return text[p.pos];
	};
	const end = function () {
		return p.pos >= text.length;
	};
	const found = function (at) {
		if (at >= text.length) {
			return '';
		}
		let till = at + 1;
		if (!isStop(text[at])) {
			while (till < text.length && till - at < 24 && !isStop(text[till])) {
				++till;
			}
		}
		return text.slice(at, till);
	};
	const fail = function (message, at, plain) {
		const pos = (at === undefined) ? p.pos : at;
		throw new ParseError(pos, message, plain ? null : found(pos));
	};
	const comment = function () {
		const till = commentEnd(text, p.pos);
		if (till < 0) {
			fail('Unterminated comment', p.pos, true);
		}
		p.pos = till;
	};
	const ws = function () {
		while (!end()) {
			if (isSpace(peek())) {
				++p.pos;
			} else if (commentAt(text, p.pos)) {
				comment();
			} else {
				break;
			}
		}
	};
	const separators = function () {
		while (!end()) {
			if (isSpace(peek()) || peek() === ',') {
				++p.pos;
			} else if (commentAt(text, p.pos)) {
				comment();
			} else {
				break;
			}
		}
	};
	const readName = function () {
		const start = p.pos;
		if (end() || !kIdentStart.test(peek())) {
			return '';
		}
		while (!end() && kNameChar.test(peek())) {
			++p.pos;
		}
		return text.slice(start, p.pos);
	};
	const string = function () {
		const quote = peek();
		const start = p.pos;
		let result = '';
		++p.pos;
		for (;;) {
			if (end()) {
				fail('Unterminated string', start, true);
			}
			const c = text[p.pos++];
			if (c === quote) {
				return result;
			} else if (c !== '\\') {
				result += c;
				continue;
			} else if (end()) {
				fail('Unterminated string', start, true);
			}
			const e = text[p.pos++];
			if (e === 'n') {
				result += '\n';
			} else if (e === 't') {
				result += '\t';
			} else if (e === 'r') {
				result += '\r';
			} else if (e === 'b') {
				result += '\b';
			} else if (e === 'f') {
				result += '\f';
			} else if (e === 'v') {
				result += '\v';
			} else if (e === '0' && !/[0-9]/.test(text[p.pos] || '')) {
				result += '\0';
			} else if (e === 'x') {
				const code = text.slice(p.pos, p.pos + 2);
				if (!/^[0-9a-fA-F]{2}$/.test(code)) {
					fail('Invalid \\x escape', p.pos - 2, true);
				}
				result += String.fromCharCode(parseInt(code, 16));
				p.pos += 2;
			} else if (e === '\r') {
				if (text[p.pos] === '\n') {
					++p.pos;
				}
			} else if (e === '\n' || e === '\u2028' || e === '\u2029') {
				continue;
			} else if (e === 'u') {
				const code = text.slice(p.pos, p.pos + 4);
				if (!/^[0-9a-fA-F]{4}$/.test(code)) {
					fail('Invalid \\u escape', p.pos - 2, true);
				}
				result += String.fromCharCode(parseInt(code, 16));
				p.pos += 4;
			} else {
				result += e;
			}
		}
	};
	const key = function () {
		if (peek() === '"' || peek() === '\'') {
			return string();
		}
		const start = p.pos;
		if (end() || !kIdentStart.test(peek())) {
			fail('Expected a field name');
		}
		while (!end() && kIdentChar.test(peek())) {
			++p.pos;
		}
		return text.slice(start, p.pos);
	};
	const fields = function (close, named) {
		const result = { name: '', f: [] };
		const seen = new Set();
		for (;;) {
			separators();
			if (end()) {
				if (close) {
					fail('Expected \'' + close + '\'');
				}
				return result;
			} else if (peek() === close) {
				return result;
			}
			const at = p.pos;
			const name = key();
			ws();
			if (peek() !== ':') {
				fail('Expected \':\' after the field name');
			}
			++p.pos;
			ws();
			const valueAt = p.pos;
			const value = parseValue();
			if (named && name === '_') {
				if (!value || (value.s === undefined && value.w === undefined && !(value.o && !value.f.length))) {
					fail('Expected the constructor name', valueAt);
				}
				result.name = (value.s !== undefined) ? value.s : (value.w !== undefined) ? value.w : value.o;
				if (!kName.test(result.name)) {
					fail('Expected the constructor name', valueAt);
				}
				continue;
			} else if (named && name === '_error' && !result.name) {
				result.failed = true;
				continue;
			} else if (seen.has(name)) {
				const error = new ParseError(at, 'Duplicate field', null);
				error.name = name;
				throw error;
			}
			seen.add(name);
			if (value) {
				result.f.push([name, value]);
			}
		}
	};
	const object = function () {
		const start = p.pos;
		++p.pos;
		ws();
		let named = true;
		let name = '';
		if (!end() && kIdentStart.test(peek())) {
			const save = p.pos;
			name = readName();
			ws();
			if (peek() === ':') {
				p.pos = save;
				name = '';
			} else {
				named = false;
			}
		} else if (peek() !== '"' && peek() !== '\'') {
			fail('Expected a constructor name');
		}
		const result = fields('}', named);
		++p.pos;
		if (named) {
			if (!result.name && result.failed && !result.f.length) {
				return null;
			} else if (!result.name) {
				fail('Expected "_" with the constructor name', start, true);
			}
			name = result.name;
		}
		return { o: name, f: result.f };
	};
	const vector = function () {
		++p.pos;
		const items = [];
		for (;;) {
			separators();
			if (end()) {
				fail('Expected \']\'');
			} else if (peek() === ']') {
				++p.pos;
				return { v: items };
			}
			const item = parseValue();
			if (item) {
				items.push(item);
			}
		}
	};
	const parseValue = function () {
		const c = peek();
		if (c === '"' || c === '\'') {
			return { s: string() };
		} else if (c === '[') {
			return vector();
		} else if (c === '{') {
			return object();
		} else if (isStop(c) || c === ':') {
			fail('Expected a value');
		}
		const start = p.pos;
		while (!end() && !wordEndsAt(text, p.pos)) {
			++p.pos;
		}
		const word = text.slice(start, p.pos);
		const big = bigIntText(word);
		if (/^[+-]?(?:Infinity|NaN)$/.test(word)) {
			fail('Can\'t send Infinity or NaN, use a finite number', start);
		} else if (big !== null) {
			return { n: big };
		} else if (peek() === '(' && kName.test(word)) {
			++p.pos;
			const result = fields(')', false);
			++p.pos;
			return { o: word, f: result.f };
		} else if (word === 'true' || word === 'false') {
			return { b: word === 'true' };
		} else if (word === 'null') {
			return null;
		} else if (kNumber.test(word)) {
			return { n: numberText(word) };
		} else if (isKnown(word)) {
			return { o: word, f: [] };
		}
		return { w: word };
	};
	p.request = function () {
		ws();
		if (end()) {
			fail('Empty request', 0, true);
		}
		let result;
		if (peek() === '{') {
			result = object();
			if (!result) {
				fail('Expected a method name', 0, true);
			}
		} else {
			const name = readName();
			if (!name) {
				fail('Expected a method name');
			}
			if (peek() === '(') {
				++p.pos;
				result = { o: name, f: fields(')', false).f };
				++p.pos;
			} else {
				if (!end() && !isSpace(peek()) && peek() !== ',' && !commentAt(text, p.pos)) {
					fail('Expected a space or \'(\' after the method name');
				}
				result = { o: name, f: fields('', false).f };
			}
		}
		ws();
		if (!end()) {
			fail('Expected the end of the request');
		}
		return result;
	};
	p.value = function () {
		ws();
		if (end()) {
			fail('Expected a value');
		}
		const result = parseValue();
		ws();
		if (!end()) {
			fail('Expected the end of the value');
		}
		return result;
	};
	p.fieldList = function () {
		const result = fields('', false).f;
		return result;
	};
	return p;
}

function parseRequest(text) {
	return normalizeRequest(makeParser(text).request());
}

function parseValueText(text, type) {
	return normalizeValue(makeParser(text).value(), type);
}

function parseFieldList(text, combinator) {
	return normalizeFields(makeParser(text).fieldList(), combinator);
}

function normalizeFields(fields, combinator) {
	return fields.map(function (field) {
		const param = paramOf(combinator, field[0]);
		return [field[0], normalizeValue(field[1], param ? param.type : '')];
	});
}

function normalizeObject(value, method) {
	return { o: value.o, f: normalizeFields(value.f, combinatorOf(value.o, method)) };
}

function normalizeRequest(value) {
	return normalizeObject(value, true);
}

function normalizeValue(value, type) {
	if (!value) {
		return value;
	} else if (value.o !== undefined) {
		return normalizeObject(value, false);
	} else if (value.v) {
		const element = vectorElement(type);
		return { v: value.v.map(function (item) {
			return normalizeValue(item, element);
		}) };
	} else if (!type) {
		return value;
	} else if (value.w !== undefined && type === 'string') {
		return { s: value.w };
	} else if (value.s !== undefined && type === 'bytes' && /^0[xX](?:[0-9a-fA-F]{2})+$/.test(value.s)) {
		return { n: value.s };
	} else if (value.s === undefined || type === 'string' || type === 'bytes') {
		return value;
	}
	const text = value.s;
	if (kNumericTypes.has(type)) {
		const big = bigIntText(text);
		return (big !== null) ? { n: big } : kNumber.test(text) ? { n: numberText(text) } : value;
	} else if ((type === 'Bool' || type === 'true') && (text === 'true' || text === 'false')) {
		return { b: text === 'true' };
	} else if (schema.ctors.has(text)) {
		return { o: text, f: [] };
	} else if (isWordText(text)) {
		return { w: text };
	}
	return value;
}

function quote(text) {
	return JSON.stringify(text);
}

function bareName(name) {
	return isKnown(name) ? name : '{' + name + '}';
}

function fieldsText(fields) {
	return fields.map(function (field) {
		return field[0] + ':' + valueText(field[1]);
	}).join(' ');
}

function valueText(value) {
	if (value.o !== undefined) {
		return value.f.length ? '{' + value.o + ' ' + fieldsText(value.f) + '}' : bareName(value.o);
	} else if (value.v) {
		return '[' + value.v.map(valueText).join(', ') + ']';
	} else if (value.s !== undefined) {
		return quote(value.s);
	} else if (value.b !== undefined) {
		return value.b ? 'true' : 'false';
	} else if (value.n !== undefined) {
		return value.n;
	}
	return value.w;
}

function requestText(value) {
	return value.f.length ? value.o + ' ' + fieldsText(value.f) : value.o;
}

function strictNumber(text) {
	const hex = /^([+-]?)0[xX]([0-9a-fA-F]+)$/.exec(text);
	if (hex) {
		const digits = BigInt('0x' + hex[2]).toString();
		return (hex[1] === '-' && digits !== '0') ? '-' + digits : digits;
	}
	const match = /^([+-]?)(\d*)(?:\.(\d*))?([eE][+-]?\d+)?$/.exec(text);
	if (!match) {
		return quote(text);
	}
	const whole = match[2].replace(/^0+(?=\d)/, '') || '0';
	const fraction = match[3] ? '.' + match[3] : '';
	return (match[1] === '-' ? '-' : '') + whole + fraction + (match[4] || '');
}

function jsonLine(value, strict) {
	if (value.o !== undefined) {
		return '{' + [quote('_') + ': ' + quote(value.o)].concat(value.f.map(function (field) {
			return quote(field[0]) + ': ' + jsonLine(field[1], strict);
		})).join(', ') + '}';
	} else if (value.v) {
		return '[' + value.v.map(function (item) {
			return jsonLine(item, strict);
		}).join(', ') + ']';
	} else if (value.s !== undefined) {
		return quote(value.s);
	} else if (value.b !== undefined) {
		return value.b ? 'true' : 'false';
	} else if (value.n !== undefined) {
		return strict ? strictNumber(value.n) : value.n;
	}
	return quote(value.w);
}

function jsonText(value, indent, used, strict) {
	const line = jsonLine(value, strict);
	if (indent + used + line.length <= kJsonWidth || (value.o === undefined && !value.v)
		|| (value.v && !value.v.length)) {
		return line;
	}
	const inner = ' '.repeat(indent + 2);
	const items = [];
	if (value.o !== undefined) {
		items.push(inner + quote('_') + ': ' + quote(value.o));
		for (const field of value.f) {
			const prefix = quote(field[0]) + ': ';
			items.push(inner + prefix + jsonText(field[1], indent + 2, prefix.length, strict));
		}
		return '{\n' + items.join(',\n') + '\n' + ' '.repeat(indent) + '}';
	}
	for (const item of value.v) {
		items.push(inner + jsonText(item, indent + 2, 0, strict));
	}
	return '[\n' + items.join(',\n') + '\n' + ' '.repeat(indent) + ']';
}

function requestJson(value) {
	return jsonText(value, 0, 0, false);
}

function requestJsonStrict(value) {
	return jsonText(value, 0, 0, true);
}

function nodeJsonValue(node) {
	if ('err' in node) {
		return { _error: node.err };
	} else if ('o' in node) {
		const result = { _: node.o };
		for (const field of node.f) {
			result[field[0]] = nodeJsonValue(field[1]);
		}
		return result;
	} else if ('v' in node) {
		return node.v.map(nodeJsonValue);
	} else if ('g' in node) {
		return true;
	} else if (node.t === 'INT' || node.t === 'DOUBLE') {
		const number = Number(node.s);
		return isFinite(number) ? number : node.s;
	} else if (node.t === 'BOOL') {
		return node.s === 'true';
	} else if (node.t === 'BYTES' || node.t === 'INT128' || node.t === 'INT256') {
		return '0x' + node.s;
	}
	return node.s;
}

function nodeJson(node) {
	return JSON.stringify(nodeJsonValue(node), null, 2);
}

function nodeNested(node) {
	return ('o' in node && node.f.length > 0) || ('v' in node && node.v.length > 0);
}

function nodeTl(node, indent) {
	indent = indent || 0;
	if ('err' in node) {
		return 'null';
	} else if ('g' in node) {
		return 'true';
	} else if ('o' in node) {
		if (!node.f.length) {
			return bareName(node.o);
		}
		const parts = node.f.map(function (field) {
			return [field[0], nodeTl(field[1], indent + 2)];
		});
		const multi = node.f.some(function (field) {
			return nodeNested(field[1]);
		});
		if (!multi) {
			return '{' + node.o + ' ' + parts.map(function (part) {
				return part[0] + ':' + part[1];
			}).join(' ') + '}';
		}
		const inner = ' '.repeat(indent + 2);
		return '{' + node.o + '\n' + parts.map(function (part) {
			return inner + part[0] + ':' + part[1];
		}).join('\n') + '\n' + ' '.repeat(indent) + '}';
	} else if ('v' in node) {
		if (!node.v.length) {
			return '[]';
		}
		const items = node.v.filter(function (item) {
			return !('err' in item);
		});
		const multi = items.some(nodeNested);
		if (!multi) {
			return '[' + items.map(function (item) {
				return nodeTl(item, indent);
			}).join(', ') + ']';
		}
		const inner = ' '.repeat(indent + 2);
		return '[\n' + items.map(function (item) {
			return inner + nodeTl(item, indent + 2);
		}).join(',\n') + '\n' + ' '.repeat(indent) + ']';
	} else if (node.t === 'STRING') {
		return quote(node.s);
	} else if (node.t === 'BYTES' && !node.s) {
		return '""';
	} else if (node.t === 'BYTES' || node.t === 'INT128' || node.t === 'INT256') {
		return '0x' + node.s;
	}
	return node.s;
}

function base64OfHex(text) {
	let binary = '';
	for (let i = 0; i + 1 < text.length; i += 2) {
		binary += String.fromCharCode(parseInt(text.substr(i, 2), 16));
	}
	return btoa(binary);
}

function isPeerType(type) {
	const element = vectorElement(type) || type || '';
	return kPeerTypes.has(element[0] === '%' ? element.slice(1) : element);
}

function peerTypeOf(type) {
	const element = vectorElement(type) || type || '';
	return element[0] === '%' ? element.slice(1) : element;
}

function peerToken(peer) {
	return peer.u ? '@' + peer.u : String(peer.id || '');
}

function peerFits(kind, type) {
	if (type === 'InputUser') {
		return kind === 'user';
	} else if (type === 'InputChannel') {
		return kind === 'channel' || kind === 'group';
	}
	return true;
}

function collectPeerWords(value, type, out) {
	if (!value || !type) {
		return;
	} else if (value.v) {
		const element = vectorElement(type);
		for (const item of value.v) {
			collectPeerWords(item, element, out);
		}
		return;
	} else if (value.o !== undefined) {
		const combinator = combinatorOf(value.o, type === '!X');
		for (const field of value.f) {
			const param = paramOf(combinator, field[0]);
			if (param) {
				collectPeerWords(field[1], param.type, out);
			}
		}
		return;
	}
	const text = (value.w !== undefined) ? value.w : (value.n !== undefined) ? value.n : value.s;
	const lower = String(text || '').toLowerCase();
	if (text && isPeerType(type) && lower !== 'me' && lower !== '@me' && lower !== 'self') {
		out.push({ text: String(text), type: peerTypeOf(type) });
	}
}

function historyPeers() {
	const result = [];
	for (const item of state.history) {
		let value = null;
		try {
			value = parseRequest(item.t);
		} catch (e) {
			continue;
		}
		collectPeerWords(value, '!X', result);
	}
	return result;
}

function knownPeers(type) {
	const result = [];
	const seen = new Set();
	const named = new Map();
	for (const peer of state.peers) {
		named.set(peerToken(peer).toLowerCase(), peer);
		named.set(String(peer.id), peer);
	}
	for (const used of historyPeers()) {
		const key = used.text.toLowerCase();
		if (seen.has(key) || used.type !== type) {
			continue;
		}
		seen.add(key);
		const peer = named.get(key);
		result.push({ text: used.text, name: peer ? peer.n : '', kind: peer ? peer.k : '', recent: true });
	}
	for (const peer of state.peers) {
		const text = peerToken(peer);
		const key = text.toLowerCase();
		if (!text || seen.has(key) || seen.has(String(peer.id)) || !peerFits(peer.k, type)) {
			continue;
		}
		seen.add(key);
		result.push({ text: text, name: peer.n, kind: peer.k, recent: false });
	}
	return result;
}

function peerExample(type) {
	const list = (schema.byType.get(type) || []).slice().sort(function (a, b) {
		return (/User$/.test(b.name) ? 1 : 0) - (/User$/.test(a.name) ? 1 : 0);
	});
	for (const ctor of list) {
		const params = visibleParams(ctor);
		if (params.length && !/Empty$|FromMessage$/.test(ctor.name)) {
			return '{' + ctor.name + ' ' + params.map(function (param) {
				return param.name + ':\u2026';
			}).join(' ') + '}';
		}
	}
	return '';
}

function isBareType(type) {
	if (type[0] === '%') {
		return true;
	}
	const last = type.slice(type.lastIndexOf('.') + 1);
	return /^[a-z]/.test(last);
}

function valueLabel(value) {
	if (value.o !== undefined) {
		return value.o;
	} else if (value.v) {
		return '[\u2026]';
	} else if (value.b !== undefined) {
		return value.b ? 'true' : 'false';
	} else if (value.n !== undefined) {
		return value.n;
	} else if (value.s !== undefined) {
		return quote(value.s);
	}
	return String(value.w);
}

function joinPath(path, key) {
	return path ? (key[0] === '[' ? path + key : path + '.' + key) : key;
}

function checkObject(value, combinator, path, issues) {
	const present = new Set();
	for (const field of value.f) {
		const name = field[0];
		const param = paramOf(combinator, name);
		present.add(name);
		if (!param) {
			issues.push({ kind: 'unknown', path: joinPath(path, name), owner: combinator.name });
		} else if (param.type !== '#') {
			checkValue(field[1], param.type, joinPath(path, name), issues);
		}
	}
	for (const param of visibleParams(combinator)) {
		if (!param.flag && param.type !== 'true' && !present.has(param.name)) {
			issues.push({ kind: 'missing', path: joinPath(path, param.name), type: param.type, param: param.name });
		}
	}
}

function checkValue(value, type, path, issues) {
	if (!value || !type) {
		return;
	}
	const mismatch = function (expected) {
		issues.push({ kind: 'type', path: path, expected: expected, got: valueLabel(value) });
	};
	const scalar = (value.n !== undefined || value.s !== undefined || value.w !== undefined);
	const element = vectorElement(type);
	if (element) {
		if (value.v) {
			value.v.forEach(function (item, index) {
				checkValue(item, element, joinPath(path, '[' + index + ']'), issues);
			});
		} else {
			checkValue(value, element, path, issues);
		}
		return;
	} else if (kNumericTypes.has(type)) {
		if (value.n === undefined && !(value.s !== undefined && kNumber.test(value.s))) {
			mismatch(type);
		}
		return;
	} else if (type === 'string' || type === 'bytes') {
		if (!scalar) {
			mismatch(type);
		}
		return;
	} else if (type === 'true') {
		if (value.b === undefined) {
			mismatch('true');
		}
		return;
	} else if (type === 'Bool') {
		const named = value.o === 'boolTrue' || value.o === 'boolFalse';
		if (value.b === undefined && !(named && !value.f.length)) {
			mismatch('Bool');
		}
		return;
	} else if (type === '!X') {
		const method = (value.o !== undefined) ? schema.methods.get(value.o) : null;
		if (method) {
			checkObject(value, method, path, issues);
		} else {
			mismatch('a method');
		}
		return;
	}
	if (value.o === undefined) {
		if (!scalar || isBareType(type) || !kPeerTypes.has(type)) {
			mismatch(type);
		}
		return;
	}
	const ctor = schema.ctors.get(value.o);
	if (!ctor) {
		issues.push({ kind: 'type', path: path, expected: type, got: value.o, unknown: true });
		return;
	}
	const bareName = (type[0] === '%') ? type.slice(1) : type;
	const fits = (type[0] === '%')
		? ctor.type === bareName
		: isBareType(type)
		? ctor.name === type
		: (ctor.type === type || type === 'Object');
	if (!fits) {
		mismatch(type);
		return;
	}
	checkObject(value, ctor, path, issues);
}

function checkRequest(value) {
	const issues = [];
	if (!value || !schema.loaded) {
		return issues;
	}
	const method = schema.methods.get(value.o);
	if (method) {
		checkObject(value, method, '', issues);
	}
	return issues;
}

function scanIssues(text) {
	const issues = [];
	if (!schema.loaded || !text.trim()) {
		return issues;
	}
	for (const frame of scanContext(text, text.length).frames) {
		const combinator = frameCombinator(frame);
		if (!combinator) {
			continue;
		}
		const present = new Set(frame.keys);
		if (frame.key) {
			present.add(frame.key);
		}
		for (const name of present) {
			if (!paramOf(combinator, name) && name !== '_') {
				issues.push({ kind: 'unknown', path: joinPath(frame.path, name), owner: combinator.name });
			}
		}
		for (const param of visibleParams(combinator)) {
			if (!param.flag && param.type !== 'true' && !present.has(param.name)) {
				issues.push({ kind: 'missing', path: joinPath(frame.path, param.name), type: param.type, param: param.name });
			}
		}
	}
	return issues;
}

function frameCombinator(frame) {
	if (!frame || frame.kind === 'vec' || !frame.name) {
		return null;
	}
	return combinatorOf(frame.name, frame.method);
}

function slotType(frame) {
	if (frame.kind === 'vec') {
		return frame.type;
	}
	const param = paramOf(frameCombinator(frame), frame.key);
	return param ? param.type : '';
}

function unquote(text, quoteChar) {
	if (quoteChar === '"') {
		try {
			return JSON.parse('"' + text + '"');
		} catch (e) {
		}
	}
	return text.replace(/\\(.)/g, '$1');
}

function scanContext(text, caret) {
	const frames = [];
	const makeFrame = function (kind, name, type, method, path) {
		const result = {
			kind: kind,
			name: name || '',
			type: type || '',
			method: !!method,
			keys: new Set(),
			key: '',
			count: 0,
			path: path || '',
			expect: (kind === 'vec') ? 'value' : name ? 'key' : 'name',
		};
		frames.push(result);
		return result;
	};
	const stack = [makeFrame('top', '', '', true, '')];
	let root = '';
	const frame = function () {
		return stack[stack.length - 1];
	};
	const done = function (f, word) {
		if (f.kind === 'vec') {
			++f.count;
			return;
		} else if (f.expect === 'name') {
			if (word) {
				f.name = word;
			}
			f.expect = (f.kind === 'top' && !word) ? 'end' : 'key';
			return;
		}
		if (f.key === '_' && word) {
			f.name = word;
		} else if (f.key) {
			f.keys.add(f.key);
		}
		f.key = '';
		f.expect = 'key';
	};
	const open = function (kind, name) {
		const parent = frame();
		const segment = (parent.kind === 'vec') ? '[' + parent.count + ']' : parent.key;
		const path = segment ? joinPath(parent.path, segment) : parent.path;
		let child;
		if (parent.kind === 'top' && parent.expect === 'name') {
			child = makeFrame(kind, name, '', true, path);
		} else {
			const slot = slotType(parent);
			child = makeFrame(kind, name, (kind === 'vec') ? vectorElement(slot) : slot, slot === '!X', path);
		}
		stack.push(child);
	};
	const result = function (kind, start, prefix) {
		const f = frame();
		let method = '';
		for (const item of stack) {
			if (item.method && item.name) {
				method = item.name;
				break;
			}
		}
		return {
			kind: kind,
			frame: f,
			start: start,
			prefix: prefix,
			combinator: frameCombinator(f),
			type: (kind === 'value' || kind === 'string') ? slotType(f) : f.type,
			method: method || root,
			stack: stack,
			frames: frames,
		};
	};
	let i = 0;
	while (i < caret) {
		const c = text[i];
		const f = frame();
		if (isSpace(c) || c === ',') {
			++i;
			continue;
		} else if (commentAt(text, i)) {
			const till = commentEnd(text, i);
			if (till < 0 || till > caret || (till === caret && text[i + 1] === '/')) {
				return result('none', caret, '');
			}
			i = till;
			continue;
		} else if (c === '"' || c === '\'') {
			let j = i + 1;
			while (j < caret && text[j] !== c) {
				j += (text[j] === '\\') ? 2 : 1;
			}
			if (j >= caret) {
				return result((f.kind === 'vec' || f.expect === 'value') ? 'string' : 'none', i, '');
			}
			const value = unquote(text.slice(i + 1, j), c);
			i = j + 1;
			let k = i;
			while (k < caret && isSpace(text[k])) {
				++k;
			}
			if (f.kind !== 'vec' && f.expect !== 'value' && text[k] === ':') {
				f.key = value;
				f.expect = 'value';
				i = k + 1;
			} else {
				done(f, f.expect === 'name' ? '' : value);
			}
			continue;
		} else if (c === '{' || c === '[') {
			open(c === '{' ? 'obj' : 'vec', '');
			++i;
			continue;
		} else if (c === '}' || c === ']' || c === ')') {
			if (stack.length > 1) {
				const closed = stack.pop();
				if (stack.length === 1 && closed.method && closed.name) {
					root = closed.name;
				}
				done(frame(), '');
			}
			++i;
			continue;
		} else if (c === '(') {
			++i;
			continue;
		}
		let j = i;
		while (j < caret && !wordEndsAt(text, j)) {
			++j;
		}
		const word = text.slice(i, j);
		const atCaret = (j >= caret);
		if (f.kind === 'vec' || f.expect === 'value') {
			if (atCaret) {
				return result('value', i, word);
			} else if (text[j] === '(' && kName.test(word)) {
				open('obj', word);
				i = j + 1;
				continue;
			}
			done(f, word);
			i = j;
			continue;
		}
		const colon = word.indexOf(':');
		if (colon > 0 && /^[A-Za-z_][A-Za-z0-9_]*$/.test(word.slice(0, colon))) {
			f.key = word.slice(0, colon);
			f.expect = 'value';
			i += colon + 1;
			continue;
		} else if (atCaret) {
			return result(f.expect === 'name' ? (f.kind === 'top' ? 'method' : 'ctor') : 'key', i, word);
		} else if (f.expect === 'name') {
			done(f, word);
			i = (text[j] === '(') ? j + 1 : j;
			continue;
		}
		let k = j;
		while (k < caret && isSpace(text[k])) {
			++k;
		}
		if (f.expect === 'key' && text[k] === ':') {
			f.key = word;
			f.expect = 'value';
			i = k + 1;
			continue;
		}
		i = j;
	}
	const f = frame();
	if (f.kind === 'vec' || f.expect === 'value') {
		return result('value', caret, '');
	} else if (f.expect === 'name') {
		return result(f.kind === 'top' ? 'method' : 'ctor', caret, '');
	} else if (f.expect === 'key') {
		return result('key', caret, '');
	}
	return result('none', caret, '');
}

function filterItems(items, prefix) {
	const lower = prefix.toLowerCase();
	if (!lower) {
		return items.slice(0, kPopupLimit);
	}
	const bare = lower.replace(/^@/, '');
	const first = [];
	const second = [];
	for (const item of items) {
		const label = item.label.toLowerCase();
		if (label === lower && !item.exact) {
			continue;
		} else if (label.startsWith(lower)) {
			first.push(item);
		} else if (label.indexOf(lower) >= 0 || (bare && item.search && item.search.indexOf(bare) >= 0)) {
			second.push(item);
		}
		if (first.length >= kPopupLimit) {
			break;
		}
	}
	return first.concat(second).slice(0, kPopupLimit);
}

function methodItem(method, braced) {
	const fields = visibleParams(method).length > 0;
	return {
		label: method.name,
		detail: method.type,
		marker: schema.dangerous.has(method.name) ? 'danger' : '',
		insert: braced ? (fields ? '{' + method.name + ' ' : method.name) : method.name + ' ',
		reopen: braced ? fields : true,
		exact: true,
	};
}

function ctorItem(ctor, braced) {
	const fields = visibleParams(ctor).length > 0;
	return {
		label: ctor.name,
		detail: ctor.type,
		marker: '',
		insert: braced ? (fields ? '{' + ctor.name + ' ' : ctor.name) : ctor.name + (fields ? ' ' : ''),
		reopen: fields,
		exact: true,
	};
}

function valueItems(type) {
	if (!type) {
		return [];
	} else if (type === 'Bool') {
		return [
			{ label: 'true', detail: 'Bool', marker: '', insert: 'true', reopen: false },
			{ label: 'false', detail: 'Bool', marker: '', insert: 'false', reopen: false },
		];
	} else if (type === 'true') {
		return [{ label: 'true', detail: 'true', marker: '', insert: 'true', reopen: false }];
	} else if (type === '!X') {
		return schema.methodList.map(function (method) {
			return methodItem(method, true);
		});
	}
	const bare = (type[0] === '%') ? type.slice(1) : type;
	const items = [];
	if (kPeerTypes.has(bare)) {
		items.push({ label: 'me', detail: bare, marker: '', insert: 'me', reopen: false, exact: true });
		for (const peer of knownPeers(bare)) {
			items.push({
				label: peer.text,
				detail: peer.name || peer.kind || '',
				marker: peer.recent ? 'recent' : '',
				insert: peer.text,
				reopen: false,
				exact: true,
				search: (peer.name || '').toLowerCase(),
			});
		}
		items.push({ label: '@', detail: 'username', marker: '', insert: '@', reopen: false });
	}
	if (schema.byType.has(bare)) {
		for (const ctor of schema.byType.get(bare)) {
			items.push(ctorItem(ctor, true));
		}
	} else if (schema.ctors.has(bare)) {
		items.push(ctorItem(schema.ctors.get(bare), true));
	}
	return items;
}

function suggestions(context) {
	if (!schema.loaded) {
		return [];
	} else if (context.kind === 'method') {
		return filterItems(schema.methodList.map(function (method) {
			return methodItem(method, false);
		}), context.prefix);
	} else if (context.kind === 'ctor') {
		const type = context.type;
		const list = (context.frame.method || type === '!X')
			? schema.methodList
			: (schema.byType.get(type[0] === '%' ? type.slice(1) : type) || []);
		return filterItems(list.map(function (item) {
			return ctorItem(item, false);
		}), context.prefix);
	} else if (context.kind === 'key') {
		const keys = context.frame.keys;
		return filterItems(visibleParams(context.combinator).filter(function (param) {
			return !keys.has(param.name);
		}).map(function (param) {
			return {
				label: param.name,
				detail: (param.flag ? param.flag + '?' : '') + param.type,
				marker: param.flag ? 'optional' : '',
				insert: param.name + ':',
				reopen: true,
				exact: true,
			};
		}), context.prefix);
	} else if (context.kind === 'value') {
		return filterItems(valueItems(context.type), context.prefix);
	}
	return [];
}

const kMirrorProps = ['boxSizing', 'width', 'borderTopWidth', 'borderRightWidth', 'borderBottomWidth',
	'borderLeftWidth', 'borderStyle', 'paddingTop', 'paddingRight', 'paddingBottom', 'paddingLeft', 'fontStyle',
	'fontVariant', 'fontWeight', 'fontStretch', 'fontSize', 'lineHeight', 'fontFamily', 'textAlign', 'textIndent',
	'letterSpacing', 'wordSpacing', 'tabSize'];

function caretPoint(area, position) {
	if (!els.mirror) {
		els.mirror = el('div', 'mirror');
		document.body.appendChild(els.mirror);
	}
	const mirror = els.mirror;
	const style = getComputedStyle(area);
	for (const prop of kMirrorProps) {
		mirror.style[prop] = style[prop];
	}
	mirror.style.overflowY = (area.scrollHeight > area.clientHeight) ? 'scroll' : 'hidden';
	mirror.textContent = area.value.slice(0, position);
	const marker = span('', area.value.slice(position, position + 1) || '.');
	mirror.appendChild(marker);
	const rect = area.getBoundingClientRect();
	const height = parseFloat(style.lineHeight) || 18;
	return {
		x: rect.left + area.clientLeft + marker.offsetLeft - area.scrollLeft,
		y: rect.top + area.clientTop + marker.offsetTop - area.scrollTop,
		h: height,
	};
}

function popupShown() {
	return state.popup.shown;
}

function hidePopup() {
	state.popup.shown = false;
	state.popup.items = [];
	els.popup.classList.remove('shown');
}

function renderPopupItems() {
	const popup = state.popup;
	els.popup.textContent = '';
	popup.items.forEach(function (item, index) {
		const row = el('div', 'ac-item' + (index === popup.index ? ' selected' : ''));
		row.appendChild(span('ac-name', item.label));
		if (item.marker === 'danger') {
			row.appendChild(span('ac-danger ui', 'dangerous'));
		} else if (item.marker === 'optional') {
			row.appendChild(span('ac-optional ui', 'optional'));
		} else if (item.marker === 'recent') {
			row.appendChild(span('ac-optional ui', 'recent'));
		}
		row.appendChild(span('ac-detail', item.detail || ''));
		row.addEventListener('mousedown', function (e) {
			e.preventDefault();
			pickPopup(index);
		});
		els.popup.appendChild(row);
	});
}

function showPopup(target, items, start, end, point) {
	const popup = state.popup;
	popup.shown = true;
	popup.target = target;
	popup.items = items;
	popup.index = 0;
	popup.start = start;
	popup.end = end;
	renderPopupItems();
	const box = els.popup;
	box.classList.add('shown');
	const width = box.offsetWidth;
	const height = box.offsetHeight;
	const x = Math.max(4, Math.min(point.x, window.innerWidth - width - 4));
	let y = point.y + point.h + 2;
	if (y + height > window.innerHeight - 4 && point.y - height - 2 > 4) {
		y = point.y - height - 2;
	}
	box.style.left = x + 'px';
	box.style.top = y + 'px';
}

function movePopup(delta) {
	const popup = state.popup;
	const count = popup.items.length;
	popup.index = (popup.index + delta + count) % count;
	renderPopupItems();
	const row = els.popup.children[popup.index];
	if (row) {
		row.scrollIntoView({ block: 'nearest' });
	}
}

function insertText(target, from, till, text) {
	target.focus();
	target.setSelectionRange(from, till);
	if (!document.execCommand('insertText', false, text)) {
		target.setRangeText(text, from, till, 'end');
		target.dispatchEvent(new Event('input'));
	}
}

function pickPopup(index) {
	const popup = state.popup;
	const item = popup.items[index];
	const target = popup.target;
	hidePopup();
	if (!item || !target) {
		return;
	}
	if (target === els.method) {
		target.value = item.label;
		onFormMethod();
		const first = els.form.querySelector('.form-row input, .form-row select');
		if (first) {
			first.focus();
		}
		return;
	}
	let till = popup.end;
	if (item.insert.endsWith(':') && target.value[till] === ':') {
		++till;
	}
	state.forceComplete = item.reopen;
	insertText(target, popup.start, till, item.insert);
	state.forceComplete = false;
}

function complete(allowEmpty) {
	const area = els.input;
	if (state.mode !== 'text' || !schema.loaded || area.selectionStart !== area.selectionEnd
		|| document.activeElement !== area) {
		hidePopup();
		return;
	}
	const caret = area.selectionStart;
	const context = scanContext(area.value, caret);
	if (!allowEmpty && !context.prefix) {
		hidePopup();
		return;
	}
	const items = suggestions(context);
	if (!items.length) {
		hidePopup();
		return;
	}
	let end = caret;
	while (end < area.value.length && !isStop(area.value[end]) && area.value[end] !== ':') {
		++end;
	}
	showPopup(area, items, context.start, end, caretPoint(area, context.start));
}

function completeMethod() {
	const input = els.method;
	if (!schema.loaded || document.activeElement !== input) {
		hidePopup();
		return;
	}
	const prefix = input.value.trim();
	const items = prefix ? suggestions({ kind: 'method', prefix: prefix }) : [];
	if (!items.length || (items.length === 1 && items[0].label === prefix)) {
		hidePopup();
		return;
	}
	const rect = input.getBoundingClientRect();
	showPopup(input, items, 0, input.value.length, { x: rect.left, y: rect.top, h: rect.height });
}

function onPopupKey(e) {
	if (e.key === 'ArrowDown') {
		movePopup(1);
	} else if (e.key === 'ArrowUp') {
		movePopup(-1);
	} else if ((e.key === 'Tab' || e.key === 'Enter') && !e.ctrlKey && !e.metaKey && !e.shiftKey && !e.altKey) {
		pickPopup(state.popup.index);
	} else if (e.key === 'Escape') {
		hidePopup();
	} else {
		return false;
	}
	e.preventDefault();
	e.stopPropagation();
	return true;
}

function hintLine(className) {
	const line = el('div', 'hint-line' + (className ? ' ' + className : ''));
	els.hint.appendChild(line);
	return line;
}

function hintSignature(combinator, missingNames, current) {
	const line = hintLine('');
	line.appendChild(span('hint-name', combinator.name));
	for (const param of visibleParams(combinator)) {
		const missing = missingNames.has(param.name);
		const part = span('hint-param'
			+ (missing ? ' hint-missing' : '')
			+ (param.name === current ? ' hint-current' : ''));
		part.appendChild(span('hint-key', param.name));
		part.appendChild(span('json-punct', ':' + (param.flag ? param.flag + '?' : '')));
		part.appendChild(span('hint-type', param.type));
		line.appendChild(document.createTextNode(' '));
		line.appendChild(part);
	}
	const result = span('hint-param');
	result.appendChild(span('json-punct', '= '));
	result.appendChild(span('hint-type', combinator.type));
	line.appendChild(document.createTextNode(' '));
	line.appendChild(result);
	els.hint.title = signature(combinator);
}

function hintPeers(type) {
	const line = hintLine('hint-accepts');
	line.appendChild(span('hint-help ui', 'Accepts '));
	line.appendChild(span('hint-help', '@username, @me, me, t.me/username, 123456789, -100\u2026'));
	const example = peerExample(type);
	if (example) {
		line.appendChild(span('hint-help ui', ' or '));
		line.appendChild(span('hint-help', example));
	}
}

function formFocusedParam(combinator) {
	const active = document.activeElement;
	const row = (active && active.closest) ? active.closest('.form-row[data-name]') : null;
	return row ? paramOf(combinator, row.dataset.name) : null;
}

function missingAt(path) {
	const result = new Set();
	for (const issue of currentIssues()) {
		if (issue.kind !== 'missing') {
			continue;
		}
		const parent = issue.path.slice(0, Math.max(0, issue.path.length - issue.param.length - 1));
		if (parent === path && issue.path.endsWith(issue.param)) {
			result.add(issue.param);
		}
	}
	return result;
}

function updateHint() {
	const hint = els.hint;
	hint.textContent = '';
	hint.title = '';
	scheduleCheck();
	scheduleHighlight();
	if (!schema.loaded) {
		return;
	}
	if (state.mode === 'form') {
		const method = schema.methods.get(els.method.value.trim());
		if (method) {
			const focused = formFocusedParam(method);
			hintSignature(method, missingAt(''), focused ? focused.name : '');
			if (focused && isPeerType(focused.type)) {
				hintPeers(peerTypeOf(focused.type));
			}
		} else {
			hintLine('').appendChild(span('hint-help ui', 'Pick a method, fill the fields, Ctrl+Enter sends.'));
		}
		return;
	}
	const area = els.input;
	if (!area.value.trim()) {
		hintLine('').appendChild(span('hint-help ui', 'Ctrl+Enter sends, Ctrl+Space shows suggestions, F1 shows the syntax.'));
		return;
	}
	const context = scanContext(area.value, area.selectionStart);
	let combinator = context.combinator;
	let path = context.frame.path;
	let key = '';
	let slot = '';
	if ((context.kind === 'value' || context.kind === 'string') && context.frame.kind !== 'vec') {
		key = context.frame.key;
		slot = context.type;
	} else if (context.kind === 'value' || context.kind === 'string') {
		slot = context.type;
	} else if (context.kind === 'key' && paramOf(combinator, context.prefix)) {
		key = context.prefix;
		slot = paramOf(combinator, key).type;
	} else if (context.kind === 'method') {
		combinator = schema.methods.get(context.prefix) || null;
	}
	if (!combinator && context.kind !== 'method') {
		const stack = context.stack;
		for (let i = stack.length - 2; i >= 0; --i) {
			const found = frameCombinator(stack[i]);
			if (found) {
				combinator = found;
				path = stack[i].path;
				key = stack[i].key;
				break;
			}
		}
	}
	if (combinator) {
		hintSignature(combinator, missingAt(path), key);
	} else if (context.method && !schema.methods.has(context.method)) {
		const line = hintLine('');
		line.appendChild(span('hint-help ui', 'Unknown method'));
		line.appendChild(span('hint-help', ' ' + context.method));
	} else if (context.method) {
		hintSignature(schema.methods.get(context.method), missingAt(''), '');
	}
	if (slot && isPeerType(slot)) {
		hintPeers(peerTypeOf(slot));
	}
}

function issueTop(issue) {
	return issue.path.split(/[.\[]/)[0];
}

function formRawIssues() {
	const combinator = schema.methods.get(els.method.value.trim());
	const issues = [];
	if (!combinator) {
		return issues;
	}
	const present = new Set(formRaw().map(function (field) {
		return field[0];
	}));
	for (const param of visibleParams(combinator)) {
		if (!param.flag && param.type !== 'true' && !present.has(param.name)) {
			issues.push({ kind: 'missing', path: param.name, type: param.type, param: param.name });
		}
	}
	return issues;
}

function currentIssues() {
	if (!schema.loaded) {
		return [];
	} else if (state.mode !== 'form') {
		const key = state.mode + '\n' + els.input.value;
		if (state.issuesKey !== key) {
			state.issuesKey = key;
			state.issues = computeIssues();
		}
		return state.issues;
	}
	return computeIssues();
}

function computeIssues() {
	if (state.mode === 'form') {
		let value = null;
		try {
			value = formRead();
		} catch (e) {
			if (!e.parse) {
				throw e;
			}
			return formRawIssues();
		}
		return value ? checkRequest(value) : [];
	}
	const text = els.input.value;
	if (!text.trim()) {
		return [];
	}
	let value = null;
	try {
		value = parseRequest(text);
	} catch (e) {
		if (!e.parse) {
			throw e;
		}
		return scanIssues(text);
	}
	return checkRequest(value);
}

function scheduleCheck() {
	clearTimeout(state.checkTimer);
	state.checkTimer = setTimeout(runCheck, 250);
}

function checkLine(label, text) {
	const line = el('div', 'check-line');
	line.appendChild(span('check-label ui', label));
	line.appendChild(span('', text));
	els.check.appendChild(line);
	return line;
}

function markFormRows(issues) {
	for (const row of els.form.querySelectorAll('.form-row')) {
		row.classList.remove('missing', 'invalid');
		const control = row.querySelector('.form-control');
		if (control) {
			control.title = '';
		}
	}
	if (state.mode !== 'form') {
		return;
	}
	for (const issue of issues) {
		const top = issueTop(issue);
		let row = els.form.querySelector('.form-row[data-name="' + top + '"]');
		if (!row && issue.kind === 'unknown') {
			row = els.form.querySelector('.form-other');
		}
		if (!row) {
			continue;
		}
		const missing = (issue.kind === 'missing' && issue.path === top);
		row.classList.add(missing ? 'missing' : 'invalid');
		const control = row.querySelector('.form-control');
		if (control && !missing) {
			control.title = issue.path + (issue.kind === 'unknown'
				? ' ?'
				: issue.kind === 'missing'
				? ':' + issue.type
				: ': ' + issue.expected);
		}
	}
}

function runCheck() {
	const issues = currentIssues();
	const box = els.check;
	box.textContent = '';
	markFormRows(issues);
	const missing = issues.filter(function (issue) {
		return issue.kind === 'missing';
	});
	const unknown = issues.filter(function (issue) {
		return issue.kind === 'unknown';
	});
	if (missing.length && state.mode !== 'form') {
		checkLine('Missing: ', missing.map(function (issue) {
			return issue.path + ':' + issue.type;
		}).join(', ')).classList.add('check-missing');
	}
	if (unknown.length) {
		checkLine('Unknown fields: ', unknown.map(function (issue) {
			return issue.path + ' (' + issue.owner + ')';
		}).join(', '));
	}
	for (const issue of issues) {
		if (issue.kind !== 'type') {
			continue;
		}
		const line = el('div', 'check-line');
		line.appendChild(span('', issue.path + ': '));
		if (issue.unknown) {
			line.appendChild(span('check-label ui', 'unknown constructor '));
			line.appendChild(span('', issue.got));
		} else {
			line.appendChild(span('check-label ui', 'expected '));
			line.appendChild(span('', issue.expected));
			line.appendChild(span('check-label ui', ', got '));
			line.appendChild(span('', issue.got));
		}
		box.appendChild(line);
	}
	box.classList.toggle('shown', box.childNodes.length > 0);
}

function clearError() {
	els.error.textContent = '';
	els.error.classList.remove('shown');
}

function showError(error, source) {
	const box = els.error;
	box.textContent = '';
	box.classList.add('shown');
	if (error.field) {
		box.appendChild(span('', error.field + ': '));
	} else if (error.other) {
		box.appendChild(span('ui', 'Other fields: '));
	}
	let message = error.message;
	if (error.pos !== undefined && source !== undefined) {
		const lines = source.slice(0, error.pos).split('\n');
		const column = lines[lines.length - 1].length + 1;
		const where = (error.field || error.other || source.indexOf('\n') < 0)
			? 'Column ' + column
			: 'Line ' + lines.length + ', column ' + column;
		message = where + ': ' + message[0].toLowerCase() + message.slice(1);
	}
	if (error.found === '') {
		message += ', found the end of the input';
	} else if (error.found) {
		message += ', found';
	}
	box.appendChild(span('ui', message));
	if (error.found) {
		box.appendChild(span('', ' ' + quote(error.found)));
	} else if (error.name) {
		box.appendChild(span('', ' ' + error.name));
	}
}

const kHtmlEscapes = { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' };

function escapeHtml(text) {
	return text.replace(/[&<>"]/g, function (c) {
		return kHtmlEscapes[c];
	});
}

function isPeerWord(word) {
	return /^@[A-Za-z0-9_]*$/.test(word)
		|| /^(?:https?:\/\/)?(?:www\.)?(?:t\.me|telegram\.me|telegram\.dog)\//i.test(word)
		|| /^tg:\/\/resolve\?/i.test(word);
}

function nameClass(word, method) {
	if (schema.methods.has(word) || (method && kName.test(word) && !schema.ctors.has(word))) {
		return 'hl-method';
	} else if (schema.ctors.has(word)) {
		return 'hl-ctor';
	}
	return '';
}

function highlightTokens(text) {
	const out = [];
	const push = function (className, value) {
		if (value) {
			out.push(className ? '<span class="' + className + '">' + escapeHtml(value) + '</span>' : escapeHtml(value));
		}
	};
	let i = 0;
	let first = true;
	let last = '';
	let jsonKey = '';
	const nextSignificant = function (from) {
		let k = from;
		while (k < text.length) {
			if (isSpace(text[k])) {
				++k;
			} else if (commentAt(text, k)) {
				const till = commentEnd(text, k);
				if (till < 0) {
					return undefined;
				}
				k = till;
			} else {
				break;
			}
		}
		return text[k];
	};
	const valueWord = function (word, after) {
		if (word === 'true' || word === 'false' || word === 'null') {
			push('hl-literal', word);
		} else if (/^[+-]?(?:Infinity|NaN)$/.test(word)) {
			push('hl-invalid', word);
		} else if (kNumber.test(word) || bigIntText(word) !== null) {
			push('hl-number', word);
		} else if (isPeerWord(word) || (word === 'me' && (after === ':' || after === '[' || after === ','))) {
			push('hl-peer', word);
		} else if (kName.test(word)) {
			const className = nameClass(word, false);
			push(className || 'hl-word', word);
		} else {
			push('hl-word', word);
		}
	};
	while (i < text.length) {
		const c = text[i];
		if (isSpace(c)) {
			let j = i;
			while (j < text.length && isSpace(text[j])) {
				++j;
			}
			push('', text.slice(i, j));
			i = j;
			continue;
		} else if (commentAt(text, i)) {
			const till = commentEnd(text, i);
			const j = (till < 0) ? text.length : till;
			push('hl-comment', text.slice(i, j));
			i = j;
			continue;
		} else if (c === '"' || c === '\'') {
			let j = i + 1;
			while (j < text.length && text[j] !== c && (text[j] !== '\n' || text[j - 1] === '\\')) {
				j += (text[j] === '\\') ? 2 : 1;
			}
			j = (j < text.length && text[j] === c) ? j + 1 : Math.min(j, text.length);
			const literal = text.slice(i, j);
			if (nextSignificant(j) === ':' && last !== ':') {
				push('hl-key', literal);
				jsonKey = unquote(literal.slice(1, -1), c);
			} else {
				const inner = unquote(literal.slice(1, literal.length - (literal.length > 1 && literal.endsWith(c) ? 1 : 0)), c);
				const className = (jsonKey === '_') ? nameClass(inner, last === ':' && first) : '';
				push(className || (isPeerWord(inner) ? 'hl-peer' : 'hl-string'), literal);
				jsonKey = '';
				first = false;
			}
			last = '"';
			i = j;
			continue;
		} else if (c === '{' || c === '}' || c === '[' || c === ']' || c === '(' || c === ')') {
			push('hl-bracket', c);
			last = c;
			i += 1;
			continue;
		} else if (c === ',' || c === ':') {
			push('hl-punct', c);
			if (c === ',') {
				jsonKey = '';
			}
			last = c;
			i += 1;
			continue;
		}
		let j = i;
		while (j < text.length && !wordEndsAt(text, j)) {
			++j;
		}
		const word = text.slice(i, j);
		const colon = word.indexOf(':');
		const keyLike = colon > 0
			&& /^[A-Za-z_][A-Za-z0-9_]*$/.test(word.slice(0, colon))
			&& word.slice(colon + 1, colon + 3) !== '//';
		if (keyLike && last !== ':') {
			jsonKey = word.slice(0, colon);
			push('hl-key', jsonKey);
			push('hl-punct', ':');
			if (colon + 1 < word.length) {
				valueWord(word.slice(colon + 1), ':');
				last = 'w';
			} else {
				last = ':';
			}
		} else if (first && last !== ':' && kName.test(word)) {
			push('hl-method', word);
			last = 'w';
		} else if (last === '{' && kName.test(word)) {
			push(nameClass(word, false) || 'hl-ctor', word);
			last = 'w';
		} else if (text[j] === '(' && kName.test(word)) {
			push(nameClass(word, false) || 'hl-ctor', word);
			last = 'w';
		} else if (last !== ':' && last !== '[' && last !== ',' && nextSignificant(j) === ':' && /^[A-Za-z_][A-Za-z0-9_]*$/.test(word)) {
			push('hl-key', word);
			jsonKey = word;
			last = 'k';
		} else {
			valueWord(word, last);
			last = 'w';
		}
		first = false;
		i = j;
	}
	return out.join('');
}

function syncHighlightBox() {
	const area = els.input;
	const box = els.highlight;
	box.style.left = (area.offsetLeft + area.clientLeft) + 'px';
	box.style.top = (area.offsetTop + area.clientTop) + 'px';
	box.style.width = area.clientWidth + 'px';
	box.style.height = area.clientHeight + 'px';
	box.scrollTop = area.scrollTop;
	box.scrollLeft = area.scrollLeft;
}

function renderHighlight() {
	state.highlightFrame = 0;
	const text = els.input.value;
	const key = state.mode + '\n' + schema.loaded + '\n' + text;
	if (state.highlightKey !== key) {
		state.highlightKey = key;
		els.highlight.innerHTML = highlightTokens(text) + (text.endsWith('\n') || !text ? ' ' : '');
	}
	syncHighlightBox();
}

function scheduleHighlight() {
	if (!state.highlightFrame) {
		state.highlightFrame = requestAnimationFrame(renderHighlight);
	}
}

function bindHighlight() {
	const area = els.input;
	area.addEventListener('input', scheduleHighlight);
	area.addEventListener('scroll', function () {
		els.highlight.scrollTop = area.scrollTop;
		els.highlight.scrollLeft = area.scrollLeft;
	});
	area.addEventListener('compositionstart', function () {
		els.textPane.classList.add('composing');
	});
	area.addEventListener('compositionend', function () {
		els.textPane.classList.remove('composing');
		scheduleHighlight();
	});
	if (window.ResizeObserver) {
		new ResizeObserver(scheduleHighlight).observe(area);
	}
	window.addEventListener('resize', scheduleHighlight);
}

function formControl(param, value) {
	let control;
	if (param.type === 'true') {
		control = el('input', 'form-control');
		control.type = 'checkbox';
		control.checked = !!(value && value.b);
	} else if (param.type === 'Bool') {
		control = el('select', 'form-control');
		const options = param.flag ? [['', '-'], ['true', 'true'], ['false', 'false']] : [['', ''], ['true', 'true'], ['false', 'false']];
		for (const [key, label] of options) {
			const option = el('option', '', label);
			option.value = key;
			if (!key && !param.flag) {
				option.hidden = true;
			}
			control.appendChild(option);
		}
		control.value = value ? (value.b ? 'true' : 'false') : '';
	} else {
		control = el('input', 'form-control form-text');
		control.type = 'text';
		control.spellcheck = false;
		control.autocomplete = 'off';
		control.placeholder = param.type;
		control.value = value ? valueText(value) : '';
	}
	control.id = 'field-' + param.name;
	return control;
}

function formFits(param, value) {
	if (param.type === 'true' || param.type === 'Bool') {
		return value.b !== undefined;
	}
	return true;
}

function formRow(param, value) {
	const row = el('div', 'form-row');
	row.dataset.name = param.name;
	const name = el('label', 'form-name', param.name);
	if (!param.flag) {
		const mark = span('form-required', '*');
		mark.title = 'Required';
		name.appendChild(mark);
	}
	const type = el('div', 'form-type');
	if (param.flag) {
		type.appendChild(span('json-punct', param.flag + '?'));
	}
	type.appendChild(span('hint-type', param.type));
	if (param.flag) {
		type.appendChild(span('form-optional ui', 'optional'));
	}
	const control = formControl(param, value);
	name.htmlFor = control.id;
	row.appendChild(name);
	row.appendChild(type);
	row.appendChild(control);
	return row;
}

function formBuild(fields, other) {
	const box = els.form;
	box.textContent = '';
	const name = els.method.value.trim();
	const combinator = schema.methods.get(name) || null;
	const values = new Map(fields);
	const rest = [];
	const used = new Set();
	if (name && !combinator) {
		box.appendChild(el('div', 'form-note ui', schema.loaded ? 'Unknown method.' : 'The schema is not loaded.'));
	}
	for (const param of visibleParams(combinator)) {
		const value = values.get(param.name);
		const fits = !value || formFits(param, value);
		box.appendChild(formRow(param, fits ? value : null));
		if (fits) {
			used.add(param.name);
		}
	}
	for (const field of fields) {
		if (!used.has(field[0])) {
			rest.push(field);
		}
	}
	const row = el('div', 'form-row form-other');
	const label = el('label', 'form-name ui', 'Other fields');
	const hint = el('div', 'form-type');
	hint.appendChild(span('form-optional ui', 'name:value \u2026'));
	els.other = el('input', 'form-control form-text');
	els.other.type = 'text';
	els.other.id = 'other';
	els.other.spellcheck = false;
	els.other.autocomplete = 'off';
	els.other.value = [fieldsText(rest), other || ''].filter(Boolean).join(' ');
	label.htmlFor = 'other';
	row.appendChild(label);
	row.appendChild(hint);
	row.appendChild(els.other);
	box.appendChild(row);
}

function formRender(value) {
	els.method.value = value ? value.o : '';
	state.formOrder = value ? value.f.map(function (field) {
		return field[0];
	}) : [];
	formBuild(value ? value.f : [], '');
}

function formRaw() {
	const result = [];
	for (const row of els.form.querySelectorAll('.form-row[data-name]')) {
		const control = row.querySelector('.form-control');
		const name = row.dataset.name;
		if (control.type === 'checkbox') {
			if (control.checked) {
				result.push([name, 'true']);
			}
		} else if (control.value.trim()) {
			result.push([name, control.value.trim()]);
		}
	}
	return result;
}

function onFormMethod() {
	const raw = formRaw();
	const other = els.other ? els.other.value.trim() : '';
	const combinator = schema.methods.get(els.method.value.trim()) || null;
	const fields = [];
	const extra = [];
	for (const [name, text] of raw) {
		const param = paramOf(combinator, name);
		let value = null;
		try {
			value = makeParser(text).value();
		} catch (e) {
		}
		if (param && value && formFits(param, value)) {
			fields.push([name, value]);
		} else {
			extra.push(name + ':' + text);
		}
	}
	formBuild(fields, extra.concat(other ? [other] : []).join(' '));
	updateHint();
}

function formRead() {
	const name = els.method.value.trim();
	const combinator = schema.methods.get(name) || null;
	const fields = [];
	const seen = new Set();
	for (const row of els.form.querySelectorAll('.form-row[data-name]')) {
		const param = paramOf(combinator, row.dataset.name);
		const control = row.querySelector('.form-control');
		let value = null;
		if (control.type === 'checkbox') {
			value = control.checked ? { b: true } : null;
		} else if (control.tagName === 'SELECT') {
			value = control.value ? { b: control.value === 'true' } : null;
		} else if (control.value.trim()) {
			try {
				value = parseValueText(control.value, param ? param.type : '');
			} catch (e) {
				if (e.parse) {
					e.field = row.dataset.name;
					e.source = control.value;
					e.control = control;
				}
				throw e;
			}
		}
		if (value) {
			fields.push([row.dataset.name, value]);
			seen.add(row.dataset.name);
		}
	}
	const other = els.other ? els.other.value : '';
	if (other.trim()) {
		let list;
		try {
			list = parseFieldList(other, combinator);
		} catch (e) {
			if (e.parse) {
				e.other = true;
				e.source = other;
				e.control = els.other;
			}
			throw e;
		}
		for (const field of list) {
			if (seen.has(field[0])) {
				const error = new ParseError(undefined, 'Duplicate field', null);
				error.name = field[0];
				error.other = true;
				error.control = els.other;
				throw error;
			}
			seen.add(field[0]);
			fields.push(field);
		}
	}
	if (!name && !fields.length) {
		return null;
	} else if (!kName.test(name)) {
		const error = new ParseError(undefined, 'Expected a method name', null);
		error.control = els.method;
		throw error;
	}
	const order = state.formOrder;
	const rank = function (key) {
		const index = order.indexOf(key);
		return index < 0 ? order.length : index;
	};
	const sorted = fields.map(function (field, index) {
		return [rank(field[0]), index, field];
	}).sort(function (a, b) {
		return (a[0] - b[0]) || (a[1] - b[1]);
	}).map(function (item) {
		return item[2];
	});
	return { o: name, f: sorted };
}

function openUrl(path) {
	post({ event: 'open', url: kSchema + path });
}

function openRange(range) {
	if (state.result && range) {
		post({ event: 'schema', id: state.result.id, from: range[0], till: range[1] });
	}
}

function addActions(line, node) {
	const actions = span('json-actions ui');
	actions.appendChild(link('link', 'copy', function () {
		copy(nodeTl(node, 0));
	}, 'Copy as TL'));
	actions.appendChild(link('link', 'json', function () {
		copy(nodeJson(node));
	}, 'Copy as JSON'));
	if (node.t === 'BYTES') {
		actions.appendChild(link('link', 'base64', function () {
			copy(base64OfHex(node.s));
		}, 'Copy as base64'));
	}
	if (node.r) {
		actions.appendChild(link('link', 'schema', function () {
			openRange(node.r);
		}, 'Open this object on schema.jppgr.am'));
	}
	line.appendChild(actions);
}

function ctorName(node) {
	return link('json-ctor-link', '"' + node.o + '"', function () {
		openUrl('constructor/' + node.o);
	}, 'Open ' + node.o + ' on schema.jppgr.am');
}

function appendLong(line, className, full, limit, cut, more) {
	const long = full.length > limit;
	const text = span(className, long ? cut : full);
	line.appendChild(text);
	if (long) {
		const button = link('json-more ui', more, function () {
			text.textContent = full;
			button.remove();
		});
		line.appendChild(button);
	}
}

function appendString(line, value) {
	appendLong(line, 'json-string', JSON.stringify(value), kStringLimit + 2,
		JSON.stringify(value.slice(0, kStringLimit)).slice(0, -1) + '\u2026"',
		'show all ' + value.length + ' chars');
}

function appendScalar(line, node) {
	if ('err' in node) {
		line.appendChild(span('json-error', 'decode error: ' + node.err));
		return;
	} else if ('g' in node) {
		line.appendChild(span('json-bool', 'true'));
		line.appendChild(span('json-type-hint', '(' + node.g + '.' + node.b + ')'));
		return;
	}
	const type = node.t;
	if (type === 'STRING') {
		appendString(line, node.s);
		line.appendChild(span('json-type-hint', '(string)'));
	} else if (type === 'BYTES') {
		appendLong(line, 'json-string', '0x' + node.s, kBytesLimit * 2 + 2,
			'0x' + node.s.slice(0, kBytesLimit * 2) + '\u2026', 'show all ' + node.n + ' bytes');
		line.appendChild(span('json-type-hint ui', '(' + node.n + (node.n === 1 ? ' byte)' : ' bytes)')));
	} else if (type === 'LONG') {
		line.appendChild(span('json-number', '"' + node.s + '"'));
		line.appendChild(span('json-type-hint', '(long)'));
	} else if (type === 'BOOL') {
		line.appendChild(span('json-bool', node.s));
		line.appendChild(span('json-type-hint', '(bool)'));
	} else if (type === 'INT128' || type === 'INT256') {
		line.appendChild(span('json-number', '0x' + node.s));
		line.appendChild(span('json-type-hint', '(' + type.toLowerCase() + ')'));
	} else {
		line.appendChild(span('json-number', node.s));
		line.appendChild(span('json-type-hint', '(' + String(type).toLowerCase() + ')'));
	}
}

function buildChildren(container, node, depth) {
	if ('o' in node) {
		const type = el('div', 'json-line');
		type.appendChild(span('json-key', '"_"'));
		type.appendChild(span('json-punct', ': '));
		type.appendChild(ctorName(node));
		if (node.f.length) {
			type.appendChild(span('json-punct', ','));
		}
		container.appendChild(type);
		node.f.forEach(function (field, index) {
			container.appendChild(makeNode(field[1], field[0], depth + 1, index + 1 < node.f.length));
		});
	} else {
		node.v.forEach(function (item, index) {
			container.appendChild(makeNode(item, null, depth + 1, index + 1 < node.v.length));
		});
		if (node.n > node.v.length) {
			container.appendChild(el('div', 'json-line json-punct ui', '\u2026 ' + (node.n - node.v.length) + ' more could not be read'));
		}
	}
}

function makeNode(node, key, depth, comma) {
	const wrap = el('div', 'json-node');
	const line = el('div', 'json-line');
	wrap.appendChild(line);
	const object = ('o' in node);
	const vector = ('v' in node);
	if (key !== null) {
		line.appendChild(span('json-key', '"' + key + '"'));
		line.appendChild(span('json-punct', ': '));
	}
	if (object && !node.f.length) {
		line.appendChild(span('json-punct', '{ '));
		line.appendChild(span('json-key', '"_"'));
		line.appendChild(span('json-punct', ': '));
		line.appendChild(ctorName(node));
		line.appendChild(span('json-punct', ' }' + (comma ? ',' : '')));
		addActions(line, node);
		return wrap;
	} else if (vector && !node.v.length && !(node.n > 0)) {
		line.appendChild(span('json-punct', '[]' + (comma ? ',' : '')));
		addActions(line, node);
		return wrap;
	} else if (!object && !vector) {
		appendScalar(line, node);
		if (comma) {
			line.appendChild(span('json-punct', ','));
		}
		addActions(line, node);
		return wrap;
	}
	const toggle = span('json-toggle', '\u25be');
	line.insertBefore(toggle, line.firstChild);
	line.appendChild(span('json-punct', object ? '{' : '['));
	const summary = span('json-summary', object
		? ' "_": "' + node.o + '", \u2026 }' + (comma ? ',' : '')
		: ' \u2026 ]' + (comma ? ',' : ''));
	line.appendChild(summary);
	if (vector) {
		const count = (node.n === undefined) ? node.v.length : node.n;
		line.appendChild(span('json-type-hint ui', '(' + count + (count === 1 ? ' item' : ' items') + ')'));
	}
	addActions(line, node);
	const children = el('div', 'json-children');
	const tail = el('div', 'json-line');
	tail.appendChild(span('json-punct', (object ? '}' : ']') + (comma ? ',' : '')));
	wrap.appendChild(children);
	wrap.appendChild(tail);
	let built = false;
	let opened = false;
	const setOpen = function (open) {
		opened = open;
		if (open && !built) {
			built = true;
			buildChildren(children, node, depth);
		}
		toggle.textContent = open ? '\u25be' : '\u25b8';
		children.style.display = open ? '' : 'none';
		tail.style.display = open ? '' : 'none';
		summary.style.display = open ? 'none' : '';
	};
	wrap.tlSetOpen = setOpen;
	wrap.tlChildren = children;
	toggle.addEventListener('click', function () {
		setOpen(!opened);
	});
	summary.addEventListener('click', function () {
		setOpen(true);
	});
	setOpen(depth < kExpandDepth && (!vector || node.v.length <= kVectorOpenLimit));
	return wrap;
}

function walk(wrap, callback) {
	if (!wrap.tlSetOpen) {
		return;
	}
	callback(wrap);
	for (const child of wrap.tlChildren.children) {
		walk(child, callback);
	}
}

function expandAll(root) {
	walk(root, function (wrap) {
		wrap.tlSetOpen(true);
	});
}

function collapseAll(root) {
	if (!root.tlSetOpen) {
		return;
	}
	root.tlSetOpen(true);
	for (const child of root.tlChildren.children) {
		walk(child, function (wrap) {
			wrap.tlSetOpen(false);
		});
	}
}

const state = {
	tab: 'requests',
	mode: 'text',
	nextId: 0,
	pending: null,
	ticker: 0,
	result: null,
	resultToken: 0,
	history: [],
	nonce: 0,
	flashTimer: 0,
	forceComplete: false,
	formOrder: [],
	popup: { shown: false, items: [], index: 0, target: null, start: 0, end: 0 },
	modal: null,
	schemaFailed: false,
	checkTimer: 0,
	issuesKey: null,
	typed: { text: null, json: null },
	issues: [],
	highlightFrame: 0,
	highlightKey: null,
	peers: [],
};
const els = {};

function post(message) {
	if (window.external && window.external.invoke) {
		window.external.invoke(JSON.stringify(message));
	}
}

function fetchJson(path) {
	return fetch(path, { cache: 'no-store' }).then(function (response) {
		if (!response.ok) {
			throw new Error(String(response.status));
		}
		return response.json();
	});
}

function el(tag, className, text) {
	const result = document.createElement(tag);
	if (className) {
		result.className = className;
	}
	if (text !== undefined) {
		result.textContent = text;
	}
	return result;
}

function span(className, text) {
	return el('span', className, text);
}

function link(className, text, callback, title) {
	const result = span(className, text);
	result.addEventListener('click', function (e) {
		e.preventDefault();
		e.stopPropagation();
		callback();
	});
	if (title) {
		result.title = title;
	}
	return result;
}

function actionButton(text, callback, title) {
	const button = el('button', 'ui', text);
	button.type = 'button';
	if (title) {
		button.title = title;
	}
	button.addEventListener('click', callback);
	return button;
}

function flash(text, duration) {
	els.flash.textContent = text;
	els.flash.classList.add('shown');
	clearTimeout(state.flashTimer);
	state.flashTimer = setTimeout(function () {
		els.flash.classList.remove('shown');
	}, duration || 1200);
}

function copy(text) {
	post({ event: 'copy', text: text });
	flash('Copied');
}

function formatSize(size) {
	if (!size) {
		return '';
	} else if (size < 1024) {
		return size + ' B';
	} else if (size < 1024 * 1024) {
		return (size / 1024).toFixed(1) + ' KB';
	}
	return (size / 1024 / 1024).toFixed(1) + ' MB';
}

function formatTime(seconds) {
	const date = new Date(seconds * 1000);
	const now = new Date();
	const pad = function (value) {
		return String(value).padStart(2, '0');
	};
	if (date.toDateString() === now.toDateString()) {
		return pad(date.getHours()) + ':' + pad(date.getMinutes());
	}
	return date.getFullYear() + '-' + pad(date.getMonth() + 1) + '-' + pad(date.getDate());
}

function applyTheme() {
	const root = document.documentElement;
	const night = getComputedStyle(root).getPropertyValue('--td-night').trim() === '1';
	root.dataset.theme = night ? 'dark' : 'light';
}

function renderPlaceholder() {
	const box = els.output;
	box.textContent = '';
	if (state.schemaFailed) {
		const block = el('div', 'result-error');
		block.appendChild(el('div', 'error-title ui', 'Could not load the schema.'));
		block.appendChild(el('div', 'error-text ui', 'Requests can not be built without it, reopen the console to try again.'));
		box.appendChild(block);
		return;
	}
	const text = el('div', 'placeholder');
	text.appendChild(span('ui', 'Send a request to see the response here.'));
	if (schema.loaded && schema.layer) {
		text.appendChild(el('div', 'placeholder-layer ui', 'Schema layer ' + schema.layer));
	}
	box.appendChild(text);
}

function renderPending() {
	const pending = state.pending;
	els.send.disabled = !!pending || state.schemaFailed;
	els.cancel.hidden = !pending;
	els.pending.textContent = '';
	els.pending.classList.toggle('shown', !!pending);
	els.output.classList.toggle('stale', !!pending);
	if (!pending) {
		return;
	}
	els.pending.appendChild(span('pending-dot'));
	els.pending.appendChild(span('pending-method', pending.method));
	els.pending.appendChild(span('json-punct', ' \u00b7 '));
	els.pending.appendChild(pending.status
		? span('pending-status', pending.status)
		: span('pending-status ui', 'Sending'));
	els.pending.appendChild(span('json-punct', ' \u00b7 '));
	els.pendingTime = span('pending-time');
	els.pending.appendChild(els.pendingTime);
	tickPending();
}

function tickPending() {
	if (state.pending && els.pendingTime) {
		els.pendingTime.textContent = ((Date.now() - state.pending.started) / 1000).toFixed(1) + ' s';
	}
}

function startPending(pending) {
	state.pending = pending;
	clearInterval(state.ticker);
	state.ticker = setInterval(tickPending, 100);
	renderPending();
}

function stopPending() {
	const pending = state.pending;
	state.pending = null;
	clearInterval(state.ticker);
	if (state.modal && state.modal.kind === 'send') {
		hideModal();
	}
	renderPending();
	return pending;
}

function resultHead(method, data) {
	const head = el('div', 'result-head');
	head.appendChild(link('result-method link', method, function () {
		openUrl('method/' + method);
	}, 'Open ' + method + ' on schema.jppgr.am'));
	if (data.ok && data.type) {
		head.appendChild(span('json-punct', '\u2192'));
		head.appendChild(kName.test(data.type)
			? link('result-type', data.type, function () {
				openUrl('type/' + data.type);
			}, 'Open ' + data.type + ' on schema.jppgr.am')
			: span('result-type', data.type));
	}
	const meta = el('div', 'result-meta');
	if (data.applied) {
		meta.appendChild(span('result-applied ui', 'Updates applied'));
	}
	if (data.elapsed !== undefined && data.elapsed !== null) {
		meta.appendChild(span('ui', data.elapsed + ' ms'));
	}
	const size = span('result-size', formatSize(data.size));
	meta.appendChild(size);
	head.appendChild(meta);
	head.tlSize = size;
	return head;
}

function resolvedNote(data) {
	const list = Array.isArray(data.resolved) ? data.resolved : [];
	if (!list.length) {
		return null;
	}
	const note = el('div', 'result-resolved');
	note.appendChild(span('ui', 'Resolved: '));
	note.appendChild(span('', list.join(', ')));
	return note;
}

function renderFailure(method, data) {
	const box = els.output;
	box.appendChild(resultHead(method, data));
	const resolved = resolvedNote(data);
	if (resolved) {
		box.appendChild(resolved);
	}
	const block = el('div', 'result-error');
	if (data.code !== undefined && data.code !== null) {
		const title = el('div', 'error-title');
		title.appendChild(span('error-code', String(data.code)));
		const type = data.type || data.error || '';
		title.appendChild(link('error-type', type, function () {
			copy(type);
		}, 'Click to copy'));
		block.appendChild(title);
		if (data.error && data.error !== type) {
			block.appendChild(el('div', 'error-text', data.error));
		}
	} else {
		block.appendChild(el('div', 'error-title error-local' + (data.own ? ' ui' : ''), data.error || 'Request failed.'));
	}
	box.appendChild(block);
}

function renderResult(id, method, data) {
	const box = els.output;
	box.textContent = '';
	box.scrollTop = 0;
	state.result = null;
	const token = ++state.resultToken;
	if (!data.ok) {
		renderFailure(method, data);
		return;
	}
	const head = resultHead(method, data);
	box.appendChild(head);
	const resolved = resolvedNote(data);
	if (resolved) {
		box.appendChild(resolved);
	}
	const loading = el('div', 'placeholder ui', 'Loading the response\u2026');
	box.appendChild(loading);
	fetchJson('result/' + id + '.json').then(function (result) {
		if (token !== state.resultToken) {
			return;
		}
		loading.remove();
		if (!data.size && result.size) {
			head.tlSize.textContent = formatSize(result.size);
		}
		renderTree(id, result);
	}).catch(function () {
		if (token === state.resultToken) {
			loading.className = 'placeholder ui';
			loading.textContent = 'Could not load the response.';
		}
	});
}

function renderTree(id, result) {
	const box = els.output;
	const tree = result.tree;
	state.result = { id: id, tree: tree };
	const actions = el('div', 'detail-actions');
	box.appendChild(actions);
	if (result.error) {
		box.appendChild(el('div', 'note', result.error));
	}
	if (!tree) {
		return;
	}
	const root = makeNode(tree, null, 0, false);
	actions.appendChild(actionButton('Copy JSON', function () {
		copy(nodeJson(tree));
	}));
	actions.appendChild(actionButton('Copy TL', function () {
		copy(nodeTl(tree, 0));
	}, 'Copy in the console request syntax'));
	if (tree.r) {
		actions.appendChild(actionButton('Open on schema.jppgr.am', function () {
			openRange(tree.r);
		}));
	}
	actions.appendChild(actionButton('Expand all', function () {
		expandAll(root);
	}));
	actions.appendChild(actionButton('Collapse all', function () {
		collapseAll(root);
	}));
	const wrap = el('div', 'json-tree');
	wrap.appendChild(root);
	box.appendChild(wrap);
}

function finishLocal(text) {
	const pending = stopPending();
	if (pending) {
		renderResult(pending.id, pending.method, {
			ok: false,
			own: true,
			error: text,
			elapsed: Date.now() - pending.started,
		});
	}
}

function modalShown() {
	return !!state.modal;
}

function showModal(kind, id, text, ok, uiText) {
	state.modal = { kind: kind, id: id };
	els.confirmText.textContent = text;
	els.confirmText.className = uiText ? 'ui' : '';
	els.confirmOk.textContent = ok;
	els.confirmCancel.textContent = 'Cancel';
	els.confirm.classList.add('shown');
	hidePopup();
	els.confirmOk.focus();
}

function hideModal() {
	state.modal = null;
	els.confirm.classList.remove('shown');
}

function modalOk() {
	const modal = state.modal;
	hideModal();
	if (!modal) {
		return;
	} else if (modal.kind === 'clear') {
		post({ event: 'forget', index: -1 });
	} else if (state.pending && state.pending.id === modal.id) {
		const message = Object.assign({}, state.pending.message, { confirmed: true });
		state.pending.message = message;
		post(message);
	}
	focusEditor();
}

function modalCancel() {
	const modal = state.modal;
	hideModal();
	if (modal && modal.kind === 'send' && state.pending && state.pending.id === modal.id) {
		finishLocal('Cancelled.');
	}
	focusEditor();
}

function renderHistory() {
	const list = els.historyList;
	list.textContent = '';
	const items = Array.isArray(state.history) ? state.history : [];
	els.historyEmpty.style.display = items.length ? 'none' : 'block';
	els.historyClear.disabled = !items.length;
	items.forEach(function (item, index) {
		const row = el('div', 'hrow');
		row.title = item.t;
		const top = el('div', 'hrow-top');
		top.appendChild(span('hrow-method', item.m));
		const actions = span('hrow-actions');
		actions.appendChild(link('link ui', 'run', function () {
			loadHistory(index, true);
		}, 'Load and send again'));
		actions.appendChild(link('link', '\u00d7', function () {
			post({ event: 'forget', index: index });
		}, 'Forget'));
		top.appendChild(actions);
		const bottom = el('div', 'hrow-bottom');
		bottom.appendChild(span('hrow-status' + (item.ok ? '' : ' fail'), item.s));
		if (item.e) {
			bottom.appendChild(span('hrow-meta ui', item.e + ' ms'));
		}
		bottom.appendChild(span('hrow-meta', formatTime(item.d)));
		row.appendChild(top);
		row.appendChild(bottom);
		row.addEventListener('click', function () {
			loadHistory(index, false);
		});
		row.addEventListener('dblclick', function () {
			loadHistory(index, true);
		});
		list.appendChild(row);
	});
}

function loadHistory(index, run) {
	const item = state.history[index];
	if (!item) {
		return;
	}
	hidePopup();
	clearError();
	if (state.mode === 'text') {
		els.input.value = item.t;
	} else {
		let value;
		try {
			value = parseRequest(item.t);
		} catch (e) {
			if (!e.parse) {
				throw e;
			}
			state.mode = 'text';
			updateModeUi();
			els.input.value = item.t;
			reportError(e);
			return;
		}
		renderValue(value);
	}
	updateHint();
	focusEditor();
	if (run) {
		send();
	}
}

function currentValue() {
	if (state.mode === 'form') {
		return formRead();
	}
	const text = els.input.value;
	return text.trim() ? parseRequest(text) : null;
}

function reportError(error) {
	const source = (error.source !== undefined)
		? error.source
		: (state.mode !== 'form' ? els.input.value : undefined);
	showError(error, source);
	if (error.control) {
		error.control.focus();
		if (error.pos !== undefined && error.control.setSelectionRange) {
			error.control.setSelectionRange(error.pos, error.pos);
		}
	} else if (state.mode !== 'form' && error.pos !== undefined) {
		els.input.focus();
		els.input.setSelectionRange(error.pos, error.pos);
	}
}

function readValue() {
	try {
		return { value: currentValue() };
	} catch (e) {
		if (!e.parse) {
			throw e;
		}
		reportError(e);
		return null;
	}
}

function renderValue(value) {
	if (state.mode === 'form') {
		formRender(value);
	} else {
		els.input.value = value ? (state.mode === 'json' ? requestJson(value) : requestText(value)) : '';
	}
}

function updateModeUi() {
	for (const mode of ['text', 'json', 'form']) {
		els['mode-' + mode].classList.toggle('on', state.mode === mode);
	}
	const form = (state.mode === 'form');
	els.textPane.hidden = form;
	els.formPane.hidden = !form;
	els.format.hidden = form;
	els.input.placeholder = (state.mode === 'json')
		? '{"_": "messages.getHistory", "peer": "@durov", "limit": 10}'
		: 'messages.getHistory peer:@durov limit:10';
}

function setMode(mode) {
	if (mode === state.mode) {
		focusEditor();
		return;
	}
	const read = readValue();
	if (!read) {
		return;
	}
	hidePopup();
	clearError();
	const key = JSON.stringify(read.value);
	if (state.mode !== 'form') {
		state.typed[state.mode] = { source: els.input.value, key: key };
	}
	state.mode = mode;
	const typed = state.typed[mode];
	if (typed && typed.key === key) {
		els.input.value = typed.source;
	} else {
		renderValue(read.value);
	}
	updateModeUi();
	updateHint();
	focusEditor();
}

function formatInput() {
	if (state.mode === 'form') {
		return;
	}
	hidePopup();
	const read = readValue();
	if (!read || !read.value) {
		return;
	}
	clearError();
	els.input.value = (state.mode === 'json') ? requestJsonStrict(read.value) : requestText(read.value);
	state.typed[state.mode] = null;
	updateHint();
	focusEditor();
}

function pasteRequest(e) {
	const text = e.clipboardData ? e.clipboardData.getData('text/plain') : '';
	if (!/^\s*[{\/]/.test(text) && !/^\s*[A-Za-z_][A-Za-z0-9_.]*[\s(]/.test(text)) {
		return;
	}
	let value = null;
	try {
		value = parseRequest(text);
	} catch (e) {
		return;
	}
	e.preventDefault();
	hidePopup();
	clearError();
	formRender(value);
	updateHint();
}

function focusEditor() {
	if (state.mode === 'form') {
		els.method.focus();
	} else {
		els.input.focus();
	}
}

function send() {
	if (state.pending || state.schemaFailed) {
		return;
	}
	hidePopup();
	const read = readValue();
	if (!read) {
		return;
	}
	const value = read.value;
	if (!value) {
		showError(new ParseError(undefined, 'Type a request first', null));
		return;
	} else if (!schema.methods.has(value.o)) {
		const error = new ParseError(undefined, 'Unknown method', null);
		error.name = value.o;
		showError(error);
		return;
	}
	clearError();
	const id = ++state.nextId;
	const message = { event: 'send', id: id, request: value, text: requestText(value), confirmed: false };
	startPending({ id: id, method: value.o, started: Date.now(), status: '', message: message });
	post(message);
}

function cancel() {
	const pending = state.pending;
	if (pending) {
		post({ event: 'cancel', id: pending.id });
		finishLocal('Cancelled.');
	}
}

function onKey(e) {
	const command = (e.ctrlKey || e.metaKey) && !e.altKey;
	const key = e.key;
	const code = e.code;
	const close = command && (code === 'KeyW' || key === 'w' || key === 'W');
	if (command && (code === 'Tab' || key === 'Tab') && !helpShown() && !modalShown()) {
		setTab(state.tab === 'scripts' ? 'requests' : 'scripts');
		e.preventDefault();
		return;
	} else if (state.tab === 'scripts' && !modalShown()) {
		onScriptsKey(e, command, close);
		return;
	}
	if (helpShown()) {
		if (key === 'Escape' || key === 'F1') {
			toggleHelp(false);
			e.preventDefault();
		} else if (close) {
			post({ event: 'close' });
			e.preventDefault();
		}
		return;
	} else if (key === 'F1') {
		hidePopup();
		toggleHelp(true);
		e.preventDefault();
		return;
	}
	if (modalShown()) {
		if (key === 'Escape') {
			modalCancel();
			e.preventDefault();
		} else if (close) {
			post({ event: 'close' });
			e.preventDefault();
		}
		return;
	}
	if (popupShown() && !command && onPopupKey(e)) {
		return;
	}
	const digit = /^Digit([123])$/.exec(code) || /^([123])$/.exec(key);
	if (command && (key === 'Enter' || code === 'NumpadEnter')) {
		send();
	} else if (close) {
		post({ event: 'close' });
	} else if (command && digit && !e.shiftKey) {
		setMode(['text', 'json', 'form'][Number(digit[1]) - 1]);
	} else if (command && e.shiftKey && (code === 'KeyF' || key === 'f' || key === 'F')) {
		formatInput();
	} else if (command && (code === 'KeyL' || key === 'l' || key === 'L')) {
		focusEditor();
	} else if (command && (code === 'Space' || key === ' ')) {
		if (document.activeElement === els.input) {
			complete(true);
		} else if (document.activeElement === els.method) {
			completeMethod();
		}
	} else if (key === 'Escape') {
		hidePopup();
	} else {
		return;
	}
	e.preventDefault();
}

function bindDrag(handle, moveSplit) {
	handle.addEventListener('pointerdown', function (e) {
		e.preventDefault();
		handle.setPointerCapture(e.pointerId);
		hidePopup();
		const stop = function () {
			handle.removeEventListener('pointermove', moveSplit);
			handle.removeEventListener('pointerup', stop);
			handle.removeEventListener('pointercancel', stop);
		};
		handle.addEventListener('pointermove', moveSplit);
		handle.addEventListener('pointerup', stop);
		handle.addEventListener('pointercancel', stop);
	});
}

function bindSplit() {
	bindDrag(els.hsplit, function (event) {
		const rect = els.work.getBoundingClientRect();
		const y = Math.min(Math.max(event.clientY - rect.top, 120), rect.height - 120);
		els.editor.style.flexBasis = y + 'px';
	});
	bindDrag(els.vsplit, function (event) {
		const rect = els.play.getBoundingClientRect();
		const x = Math.min(Math.max(event.clientX - rect.left, 200), rect.width - 260);
		els.playEditorPane.style.flexBasis = (x / rect.width * 100).toFixed(2) + '%';
		store('playSplit', x / rect.width);
	});
}

function bindEditor() {
	const area = els.input;
	area.addEventListener('input', function (e) {
		clearError();
		const data = (e && e.data) || '';
		const trigger = /[:{[(]$/.test(data);
		complete(state.forceComplete || trigger);
		updateHint();
	});
	area.addEventListener('keyup', function (e) {
		if (/^(Arrow|Home|End|Page)/.test(e.key) && !popupShown()) {
			updateHint();
		}
	});
	area.addEventListener('keydown', function (e) {
		if (popupShown() && /^(ArrowLeft|ArrowRight|Home|End|PageUp|PageDown)$/.test(e.key)) {
			hidePopup();
		}
	});
	area.addEventListener('mousedown', hidePopup);
	area.addEventListener('click', updateHint);
	area.addEventListener('blur', hidePopup);
	area.addEventListener('scroll', hidePopup);
	area.addEventListener('input', function (e) {
		if (e.inputType === 'insertFromPaste' && state.mode === 'text' && looksLikeJson(area.value)) {
			state.mode = 'json';
			state.typed.text = null;
			hidePopup();
			updateModeUi();
			updateHint();
		}
	});
	els.method.addEventListener('paste', pasteRequest);
	els.method.addEventListener('input', function () {
		clearError();
		onFormMethod();
		completeMethod();
	});
	els.method.addEventListener('blur', hidePopup);
	els.form.addEventListener('input', function () {
		clearError();
		updateHint();
	});
	els.form.addEventListener('change', function () {
		clearError();
		updateHint();
	});
	els.form.addEventListener('focusin', updateHint);
}

function loadPeers() {
	fetchJson('peers/' + (++state.nonce) + '.json').then(function (list) {
		state.peers = Array.isArray(list) ? list : [];
	}).catch(function () {
	});
}

const kHelp = [
	['Request', [
		['messages.getHistory peer:@durov limit:10', ''],
		['messages.getHistory(peer:@durov, limit:10)', ''],
		['{"_": "messages.getHistory", "peer": "@durov", "limit": 10}', 'JSON works in any mode'],
		["{ _: 'messages.getHistory', peer: '@durov', limit: 10, }", 'JSON5: unquoted keys, single quotes, trailing commas'],
		['// line  /* block */', 'comments are skipped'],
	]],
	['Numbers', [
		['10  -100123  +5  0x1f  1.5  1e3  123n', 'kept exactly as typed, 64-bit ids are safe'],
	]],
	['Strings', [
		['"text"  \'text\'', 'escapes: \\n \\" \\u00e9 \\x41, a \\ at the line end continues the string'],
	]],
	['Flags and Bool', [
		['silent:true  pinned:false', 'flags.N?true fields left out are false', true],
		['reply_to:null', 'null drops a field, optional fields left out are not sent'],
	]],
	['Vectors', [
		['id:[1, 2, 3]  id:[1 2 3]  id:[]', 'a single value works where a vector is expected'],
	]],
	['Objects', [
		['{inputPeerUser user_id:1 access_hash:2}', ''],
		['inputPeerUser(user_id:1, access_hash:2)', ''],
		['inputPeerSelf', 'a constructor without fields'],
	]],
	['Bytes', [
		['0xdeadbeef  base64:3q2+7w==  "text"', 'bytes'],
		['0x + 32 or 64 hex digits', 'int128 and int256'],
	]],
	['Peers', [
		['me  @me  @durov  durov  t.me/durov  https://t.me/c/1234567890', 'InputPeer, InputUser, InputChannel, InputNotifyPeer and InputDialogPeer', true],
		['123456789  -1001234567890  -123456', 'user, channel and chat ids from loaded chats'],
	]],
	['Wrappers', [
		['invokeWithoutUpdates query:{users.getUsers id:[me]}', ''],
	]],
	['Keys', [
		['Ctrl+Enter', 'send'],
		['Ctrl+Space', 'suggestions'],
		['Ctrl+1  Ctrl+2  Ctrl+3', 'text, JSON and form modes'],
		['Ctrl+L', 'focus the editor'],
		['Ctrl+Tab', 'requests and scripts tabs'],
		['Ctrl+Shift+F', 'format the text or JSON'],
		['F1', 'this help'],
		['Ctrl+W', 'close the console'],
	]],
];

function buildHelp() {
	const box = els.helpBox;
	box.textContent = '';
	const head = el('div', 'help-head');
	head.appendChild(span('help-title ui', 'Syntax'));
	head.appendChild(actionButton('Close', function () {
		toggleHelp(false);
	}, 'Esc'));
	box.appendChild(head);
	const grid = el('div', 'help-grid');
	for (const [title, rows] of kHelp) {
		grid.appendChild(el('div', 'help-section ui', title));
		for (const [code, text, raw] of rows) {
			grid.appendChild(el('div', 'help-code', code));
			grid.appendChild(el('div', raw ? 'help-text' : 'help-text ui', text));
		}
	}
	box.appendChild(grid);
}

function helpShown() {
	return els.helpPanel.classList.contains('shown');
}

function toggleHelp(show) {
	if (show && !els.helpBox.firstChild) {
		buildHelp();
	}
	els.helpPanel.classList.toggle('shown', show);
	els.help.classList.toggle('on', show);
	if (!show) {
		focusEditor();
	}
}

const kLogLevels = { info: 0, warning: 1, error: 2, fault: 3 };
const kLogLimit = 2000;
const kReplHistoryLimit = 100;
const kReplLimit = 500;
const kStoragePrefix = 'mtpConsole.';
const kPreviewEntries = 5;
const kPreviewString = 40;
const kDefaultPlayground = 'const self = tg.peers.self\nconsole.log(self)\n';

const scripting = {
	opened: false,
	folder: '',
	list: [],
	selected: '',
	logs: new Map(),
	level: 0,
	search: '',
	follow: true,
	shown: 0,
	scrollFrame: 0,
	target: '',
	seq: 0,
	pending: new Map(),
	repl: [],
	cleared: new Map(),
	consoleLevel: 0,
	consoleSearch: '',
	consoleFollow: true,
	consoleFrame: 0,
	history: [],
	historyIndex: 0,
	draft: '',
	monaco: null,
	plain: false,
	loading: false,
	editor: null,
	prompt: null,
	saveTimer: 0,
	colors: null,
};

function loadStored(key, fallback) {
	try {
		const value = window.localStorage.getItem(kStoragePrefix + key);
		return (value === null) ? fallback : JSON.parse(value);
	} catch (e) {
		return fallback;
	}
}

function store(key, value) {
	try {
		window.localStorage.setItem(kStoragePrefix + key, JSON.stringify(value));
	} catch (e) {
	}
}

function uiText(text) {
	return (document.documentElement.dataset.lower === '1') ? text.toLowerCase() : text;
}

function setTab(tab) {
	const scripts = (tab === 'scripts');
	state.tab = scripts ? 'scripts' : 'requests';
	document.body.classList.toggle('tab-scripts', scripts);
	els.main.hidden = scripts;
	els.scripts.hidden = !scripts;
	els.tabRequests.classList.toggle('on', !scripts);
	els.tabScripts.classList.toggle('on', scripts);
	store('tab', state.tab);
	hidePopup();
	if (scripts) {
		showScripts();
	} else {
		focusEditor();
	}
}

function showScripts() {
	post({ event: 'scripts' });
	if (!scripting.opened) {
		scripting.opened = true;
		renderScriptList();
		renderTargets();
		selectScript(scripting.selected);
		loadMonaco();
	} else if (scripting.selected) {
		renderLog();
	} else {
		renderConsole();
	}
	if (!scripting.selected) {
		focusPrompt();
	}
}

function focusPrompt() {
	if (scripting.prompt) {
		scripting.prompt.focus();
	}
}

function normalizeScript(script) {
	const strings = function (list) {
		return Array.isArray(list) ? list.map(String) : [];
	};
	return {
		id: String(script.id || ''),
		name: String(script.name || script.id || ''),
		enabled: !!script.enabled,
		running: !!script.running,
		approval: !!script.approval,
		error: String(script.error || ''),
		requested: strings(script.requested),
		granted: strings(script.granted),
	};
}

function findScript(id) {
	return id ? (scripting.list.find(function (script) {
		return script.id === id;
	}) || null) : null;
}

function scriptState(script) {
	if (!script) {
		return ['repl', 'Scratch'];
	} else if (script.approval) {
		return ['approval', 'Waiting for approval', 'Approval'];
	} else if (script.error) {
		return ['error', 'Error'];
	} else if (script.running) {
		return ['running', 'Running'];
	} else if (!script.enabled) {
		return ['off', 'Off'];
	}
	return ['starting', 'Starting'];
}

function scriptBadge(script, short) {
	const kind = scriptState(script);
	const badge = span('badge ui state-' + kind[0], (short && kind[2]) || kind[1]);
	badge.title = kind[1];
	return badge;
}

function toggleScript(id, enabled) {
	const script = findScript(id);
	if (script) {
		script.enabled = enabled;
		renderScriptList();
		renderScriptHead();
	}
	post({ event: 'script-toggle', id: id, enabled: enabled });
}

function scriptActions(script, full) {
	const id = script.id;
	const result = [];
	const add = function (text, callback, title) {
		result.push(actionButton(text, function (e) {
			e.stopPropagation();
			callback();
		}, title));
	};
	if (script.approval) {
		add('Review', function () {
			post({ event: 'script-review', id: id });
		}, 'Review the requested permissions');
	}
	if (script.running) {
		add(full ? 'Reload' : '\u21bb', function () {
			post({ event: 'script-reload', id: id });
		}, 'Reload');
	}
	if (full) {
		add(script.enabled ? 'Turn off' : 'Turn on', function () {
			toggleScript(id, !script.enabled);
		});
	}
	return result;
}

function scriptSwitch(script) {
	const label = el('label', 'switch srow-lead');
	label.title = script.enabled ? 'Turn off' : 'Turn on';
	const input = el('input');
	input.type = 'checkbox';
	input.checked = script.enabled;
	input.addEventListener('change', function () {
		toggleScript(script.id, input.checked);
	});
	label.addEventListener('click', function (e) {
		e.stopPropagation();
	});
	label.appendChild(input);
	label.appendChild(span('switch-track'));
	return label;
}

function scriptRow(script) {
	const id = script ? script.id : '';
	const row = el('div', 'srow' + (id === scripting.selected ? ' selected' : ''));
	row.dataset.id = id;
	row.appendChild(script ? scriptSwitch(script) : span('srow-lead srow-icon', '>_'));
	row.appendChild(span(script ? 'srow-name' : 'srow-name ui', script ? script.name : 'REPL'));
	const badge = scriptBadge(script, true);
	badge.classList.add('srow-state');
	row.appendChild(badge);
	if (!script) {
		row.appendChild(span('srow-sub ui', 'Playground'));
	} else if (script.name !== script.id) {
		row.appendChild(span('srow-sub', script.id));
	}
	const actions = span('srow-actions');
	for (const button of script ? scriptActions(script, false) : []) {
		actions.appendChild(button);
	}
	row.appendChild(actions);
	row.addEventListener('click', function () {
		selectScript(id);
	});
	return row;
}

function openScriptsFolder() {
	post({ event: 'scripts-folder' });
}

function renderScriptList() {
	const box = els.scriptList;
	const top = box.scrollTop;
	box.textContent = '';
	box.appendChild(scriptRow(null));
	for (const script of scripting.list) {
		box.appendChild(scriptRow(script));
	}
	if (!scripting.list.length) {
		const empty = el('div', 'script-empty');
		empty.appendChild(el('div', 'ui', 'No scripts yet. Put .ts or .js files into the scripts folder.'));
		if (scripting.folder) {
			empty.appendChild(link('link', scripting.folder, openScriptsFolder, 'Open the scripts folder'));
		}
		box.appendChild(empty);
	}
	box.scrollTop = top;
	els.scriptsFolder.title = scripting.folder;
}

function renderScriptHead() {
	const head = els.scriptHead;
	const details = els.scriptDetails;
	head.textContent = '';
	details.textContent = '';
	const script = findScript(scripting.selected);
	if (!script) {
		return;
	}
	head.appendChild(span('shead-name', script.name));
	head.appendChild(scriptBadge(script));
	if (script.name !== script.id) {
		head.appendChild(span('shead-id', script.id));
	}
	head.appendChild(span('grow'));
	for (const button of scriptActions(script, true)) {
		head.appendChild(button);
	}
	const row = el('div', 'sdetail-row');
	row.appendChild(span('sdetail-key ui', 'Permissions'));
	const all = script.requested.concat(script.granted.filter(function (name) {
		return script.requested.indexOf(name) < 0;
	}));
	if (!all.length) {
		row.appendChild(span('sdetail-note ui', 'None requested'));
	}
	for (const name of all) {
		const granted = script.granted.indexOf(name) >= 0;
		const chip = span('perm ' + (granted ? 'granted' : 'pending'), name);
		chip.title = granted ? 'Granted' : 'Requested, not granted';
		row.appendChild(chip);
	}
	details.appendChild(row);
	if (script.error) {
		details.appendChild(el('div', 'sdetail-error', script.error));
	}
}

function renderTargets() {
	const select = els.replTarget;
	select.textContent = '';
	const scratch = el('option', '', uiText('Scratch engine'));
	scratch.value = '';
	select.appendChild(scratch);
	const target = findScript(scripting.target);
	if (!target) {
		scripting.target = '';
	}
	for (const script of scripting.list) {
		if (script.running || script === target) {
			const option = el('option', '', script.running
				? script.name
				: script.name + ' (' + uiText('not running') + ')');
			option.value = script.id;
			select.appendChild(option);
		}
	}
	select.value = scripting.target;
}

function ensureLog(id) {
	if (!scripting.logs.has(id)) {
		scripting.logs.set(id, null);
		post({ event: 'script-log', id: id });
	}
}

function selectScript(id) {
	scripting.selected = id;
	store('script', id);
	for (const row of els.scriptList.children) {
		row.classList.toggle('selected', row.dataset.id === id);
	}
	els.scriptPane.hidden = !id;
	els.play.hidden = !!id;
	if (id) {
		scripting.follow = true;
		ensureLog(id);
		renderScriptHead();
		renderLog();
	} else {
		scripting.consoleFollow = true;
		ensureLog(scripting.target);
		renderConsole();
	}
}

function normalizeLine(line) {
	const text = String((line && line.text) || '');
	const level = (line && kLogLevels[line.level] !== undefined) ? line.level : 'info';
	return {
		time: Number(line && line.time) || 0,
		level: level,
		text: text,
		lower: text.toLowerCase(),
		values: (line && Array.isArray(line.values)) ? line.values : null,
		row: null,
		crow: null,
	};
}

function logTime(ms) {
	const date = new Date(ms);
	const pad = function (value, size) {
		return String(value).padStart(size || 2, '0');
	};
	return pad(date.getHours()) + ':' + pad(date.getMinutes()) + ':' + pad(date.getSeconds())
		+ '.' + pad(date.getMilliseconds(), 3);
}

function lineVisible(line) {
	return kLogLevels[line.level] >= scripting.level
		&& (!scripting.search || line.lower.indexOf(scripting.search) >= 0);
}

function appendMarked(box, text, lower, query) {
	if (!query || lower.length !== text.length) {
		box.textContent = text;
		return;
	}
	let at = 0;
	for (let found = lower.indexOf(query); found >= 0; found = lower.indexOf(query, at)) {
		if (found > at) {
			box.appendChild(document.createTextNode(text.slice(at, found)));
		}
		box.appendChild(el('mark', '', text.slice(found, found + query.length)));
		at = found + query.length;
	}
	if (at < text.length) {
		box.appendChild(document.createTextNode(text.slice(at)));
	}
}

function valueSpan(className, text) {
	return span('v ' + className, text);
}

function quoteString(text) {
	return '\'' + text.replace(/\\/g, '\\\\').replace(/'/g, '\\\'').replace(/\n/g, '\\n').replace(/\r/g, '\\r')
		.replace(/\t/g, '\\t') + '\'';
}

function isCompound(node) {
	const kind = node[0];
	return kind === 'o' || kind === 'a' || kind === 'm' || kind === 'e';
}

function scalarNode(node, quote, short) {
	switch (node[0]) {
	case 's': {
		const full = String(node[1]);
		const cut = short && full.length > kPreviewString;
		const text = cut ? full.slice(0, kPreviewString) + '\u2026' : full;
		const value = valueSpan(quote ? 'v-string' : 'v-text', quote ? quoteString(text) : text);
		if (short || !(node[2] > 0)) {
			return value;
		}
		const wrap = span('v-wrap');
		wrap.appendChild(value);
		wrap.appendChild(valueSpan('v-more', ' \u2026 ' + node[2] + ' more chars'));
		return wrap;
	}
	case 'n': return valueSpan('v-number', String(node[1]));
	case 'b': return valueSpan('v-number', node[1] + 'n');
	case 't': return valueSpan('v-bool', node[1] ? 'true' : 'false');
	case 'l': return valueSpan('v-null', 'null');
	case 'u': return valueSpan('v-null', 'undefined');
	case 'y': return valueSpan('v-symbol', String(node[1]));
	case 'f': {
		const wrap = span('v v-fn');
		if (node[2]) {
			wrap.appendChild(span('v-fn-mark', 'class '));
			wrap.appendChild(document.createTextNode(String(node[1] || '(anonymous)')));
		} else {
			wrap.appendChild(span('v-fn-mark', '\u0192 '));
			wrap.appendChild(document.createTextNode(String(node[1] || '') + '()'));
		}
		return wrap;
	}
	case 'x': {
		const wrap = span('v');
		wrap.appendChild(span('v-class', 'Uint8Array(' + node[1] + ')'));
		if (!short) {
			wrap.appendChild(document.createTextNode(' '));
			wrap.appendChild(valueSpan('v-number', String(node[2] || '')));
		}
		return wrap;
	}
	case 'd': return valueSpan('v-date', String(node[1]));
	case 'r': return valueSpan('v-regexp', String(node[1]));
	case 'p': return valueSpan('v-class', 'Promise {\u2026}');
	case 'c': return valueSpan('v-dim', '[Circular]');
	case '\u2026': return valueSpan('v-dim', '\u2026');
	case '!': return valueSpan('v-error', '[Exception: ' + node[1] + ']');
	case 'e': return valueSpan('v-error', String(node[1]));
	}
	return valueSpan('v-dim', JSON.stringify(node));
}

function labelSpan(label) {
	return span(/^[a-z]/.test(label) ? 'v-label' : 'v-class', label);
}

function shortNode(node) {
	switch (node[0]) {
	case 'o': {
		const wrap = span('v');
		if (node[1] !== 'Object') {
			wrap.appendChild(labelSpan(node[1]));
			wrap.appendChild(document.createTextNode(' '));
		}
		wrap.appendChild(span('v-punct', '{\u2026}'));
		return wrap;
	}
	case 'a':
	case 'm': return labelSpan(String(node[1]));
	case 'e': return valueSpan('v-error', String(node[1]).split('\n')[0]);
	}
	return scalarNode(node, true, true);
}

function previewEntries(box, node, open, close, item) {
	const entries = node[2] || [];
	box.appendChild(span('v-punct', open));
	entries.slice(0, kPreviewEntries).forEach(function (entry, index) {
		if (index > 0) {
			box.appendChild(span('v-punct', ', '));
		}
		item(entry);
	});
	if (entries.length > kPreviewEntries || node[3] > 0) {
		box.appendChild(span('v-punct', entries.length ? ', \u2026' : '\u2026'));
	}
	box.appendChild(span('v-punct', close));
}

function previewNode(node) {
	const box = span('v-preview');
	const kind = node[0];
	if (kind === 'e') {
		box.appendChild(valueSpan('v-error', String(node[1])));
		return box;
	}
	const label = String(node[1]);
	if (kind !== 'o' || label !== 'Object') {
		box.appendChild(labelSpan(label));
		box.appendChild(document.createTextNode(' '));
	}
	if (kind === 'o') {
		previewEntries(box, node, '{', '}', function (entry) {
			box.appendChild(span('v-key', String(entry[0])));
			box.appendChild(span('v-punct', ': '));
			box.appendChild(shortNode(entry[1]));
		});
	} else if (kind === 'a') {
		previewEntries(box, node, '[', ']', function (entry) {
			if (!/^\d+$/.test(String(entry[0]))) {
				box.appendChild(span('v-key', String(entry[0])));
				box.appendChild(span('v-punct', ': '));
			}
			box.appendChild(shortNode(entry[1]));
		});
	} else {
		previewEntries(box, node, '{', '}', function (entry) {
			box.appendChild(shortNode(entry[0]));
			if (entry.length > 1) {
				box.appendChild(span('v-punct', ' => '));
				box.appendChild(shortNode(entry[1]));
			}
		});
	}
	return box;
}

function childRows(node) {
	const box = span('v-children');
	if (node[0] === 'e') {
		box.appendChild(span('v-stack', String(node[2] || node[1])));
		return box;
	}
	const map = (node[0] === 'm');
	for (const entry of node[2] || []) {
		const row = span('v-row');
		if (map && entry.length < 2) {
			row.appendChild(treeNode(entry[0], null));
		} else if (map) {
			const key = span('v-key-wrap');
			key.appendChild(shortNode(entry[0]));
			key.appendChild(span('v-punct', ' => '));
			row.appendChild(treeNode(entry[1], key));
		} else {
			const key = span('v-key-wrap');
			key.appendChild(span('v-key', String(entry[0])));
			key.appendChild(span('v-punct', ': '));
			row.appendChild(treeNode(entry[1], key));
		}
		box.appendChild(row);
	}
	if (node[3] > 0) {
		box.appendChild(span('v-row v-more', '\u2026 ' + node[3] + ' more'));
	}
	return box;
}

function treeNode(node, key) {
	if (!Array.isArray(node)) {
		return valueSpan('v-dim', String(node));
	}
	const compound = isCompound(node) && (node[0] !== 'e' || !!node[2]);
	const wrap = span('v-tree');
	const head = span('v-head');
	const toggle = span('v-toggle', compound ? '\u25b8' : '');
	head.appendChild(toggle);
	if (key) {
		head.appendChild(key);
	}
	head.appendChild(compound ? previewNode(node) : scalarNode(node, true, false));
	wrap.appendChild(head);
	if (!compound) {
		wrap.classList.add('leaf');
		return wrap;
	}
	let children = null;
	head.addEventListener('click', function (e) {
		e.stopPropagation();
		const open = !wrap.classList.contains('open');
		wrap.classList.toggle('open', open);
		toggle.textContent = open ? '\u25be' : '\u25b8';
		if (open && !children) {
			children = childRows(node);
			wrap.appendChild(children);
		}
		children.hidden = !open;
	});
	return wrap;
}

function appendValues(box, values) {
	values.forEach(function (node, index) {
		if (index > 0) {
			box.appendChild(document.createTextNode(' '));
		}
		box.appendChild((Array.isArray(node) && node[0] === 's') ? scalarNode(node, false, false) : treeNode(node, null));
	});
}

function lineContent(line) {
	const text = span('lrow-text');
	if (line.values) {
		appendValues(text, line.values);
	} else {
		appendMarked(text, line.text, line.lower, scripting.selected ? scripting.search : scripting.consoleSearch);
	}
	return text;
}

function logRow(line) {
	const row = el('div', 'lrow lvl-' + line.level);
	const time = span('lrow-time', logTime(line.time));
	time.title = new Date(line.time).toLocaleString();
	row.appendChild(time);
	row.appendChild(span('lrow-level', line.level));
	row.appendChild(lineContent(line));
	line.row = row;
	return row;
}

function updateLogCount() {
	const lines = scripting.logs.get(scripting.selected);
	const total = lines ? lines.length : 0;
	const filtered = scripting.level > 0 || !!scripting.search;
	els.logCount.textContent = !lines
		? ''
		: filtered
		? scripting.shown + ' of ' + total + ' lines'
		: total + (total === 1 ? ' line' : ' lines');
}

function logEmpty(text) {
	els.log.appendChild(el('div', 'log-empty ui', text));
}

function renderLog() {
	const box = els.log;
	box.textContent = '';
	scripting.shown = 0;
	const lines = scripting.logs.get(scripting.selected);
	if (!lines) {
		logEmpty('Loading the log\u2026');
		updateLogCount();
		return;
	}
	const fragment = document.createDocumentFragment();
	for (const line of lines) {
		line.row = null;
		if (lineVisible(line)) {
			fragment.appendChild(logRow(line));
			++scripting.shown;
		}
	}
	box.appendChild(fragment);
	if (!scripting.shown) {
		logEmpty(lines.length ? 'No lines match the filter.' : 'The log is empty.');
	}
	updateLogCount();
	els.logFollow.hidden = scripting.follow;
	if (scripting.follow) {
		box.scrollTop = box.scrollHeight;
	}
}

function scheduleLogScroll() {
	if (!scripting.scrollFrame) {
		scripting.scrollFrame = requestAnimationFrame(function () {
			scripting.scrollFrame = 0;
			if (scripting.follow) {
				els.log.scrollTop = els.log.scrollHeight;
			}
		});
	}
}

function appendLogLine(id, raw) {
	const lines = scripting.logs.get(id);
	if (!lines) {
		return;
	}
	const line = normalizeLine(raw);
	lines.push(line);
	const dropped = (lines.length > kLogLimit) ? lines.splice(0, lines.length - kLogLimit) : [];
	for (const old of dropped) {
		if (old.row) {
			old.row.remove();
			old.row = null;
			--scripting.shown;
		}
		if (old.crow) {
			old.crow.remove();
			old.crow = null;
		}
	}
	if (els.scripts.hidden) {
		return;
	} else if (scripting.selected && id === scripting.selected) {
		if (lineVisible(line)) {
			const empty = els.log.querySelector('.log-empty');
			if (empty) {
				empty.remove();
			}
			els.log.appendChild(logRow(line));
			++scripting.shown;
			if (scripting.follow) {
				scheduleLogScroll();
			}
		}
		updateLogCount();
	} else if (!scripting.selected && id === scripting.target
		&& line.time >= (scripting.cleared.get(id) || 0)) {
		appendConsoleItem(line);
	}
}

function setLogLevel(level) {
	scripting.level = level;
	for (const button of els.logLevels.children) {
		button.classList.toggle('on', Number(button.dataset.level) === level);
	}
	renderLog();
}

function copyLog() {
	const lines = scripting.logs.get(scripting.selected) || [];
	const text = lines.filter(lineVisible).map(function (line) {
		return logTime(line.time) + ' ' + line.level + ' ' + line.text;
	}).join('\n');
	if (text) {
		copy(text);
	}
}

function pushReplHistory(code) {
	const list = scripting.history;
	if (list[list.length - 1] !== code) {
		list.push(code);
	}
	if (list.length > kReplHistoryLimit) {
		list.splice(0, list.length - kReplHistoryLimit);
	}
	store('replHistory', list);
	scripting.historyIndex = list.length;
	scripting.draft = '';
}

function replItem(kind, target, fields) {
	const item = { kind: kind, time: Date.now(), target: target, crow: null };
	for (const key of Object.keys(fields)) {
		item[key] = fields[key];
	}
	return item;
}

function pushReplItem(item) {
	scripting.repl.push(item);
	if (scripting.repl.length > kReplLimit) {
		for (const old of scripting.repl.splice(0, scripting.repl.length - kReplLimit)) {
			if (old.crow) {
				old.crow.remove();
				old.crow = null;
			}
		}
	}
	if (!els.scripts.hidden && !scripting.selected && item.target === scripting.target) {
		appendConsoleItem(item);
	}
}

function consoleItems() {
	const target = scripting.target;
	const since = scripting.cleared.get(target) || 0;
	const lines = (scripting.logs.get(target) || []).filter(function (line) {
		return line.time >= since;
	});
	const repl = scripting.repl.filter(function (item) {
		return item.target === target;
	});
	const result = [];
	let i = 0;
	let j = 0;
	while (i < lines.length || j < repl.length) {
		if (j >= repl.length || (i < lines.length && lines[i].time <= repl[j].time)) {
			result.push(lines[i++]);
		} else {
			result.push(repl[j++]);
		}
	}
	return result;
}

function consoleVisible(item) {
	const level = (item.kind === 'input')
		? 0
		: (item.kind === 'result')
		? (item.ok ? 0 : 2)
		: kLogLevels[item.level];
	return (level >= scripting.consoleLevel)
		&& (!scripting.consoleSearch || item.lower.indexOf(scripting.consoleSearch) >= 0);
}

function consoleRow(item) {
	let row;
	if (item.kind === 'input') {
		row = el('div', 'crow crow-input');
		row.appendChild(span('crow-mark', '\u203a'));
		const shown = item.code.replace(/\s+$/, '');
		const source = el('pre', 'crow-code', shown);
		row.appendChild(source);
		row.title = 'Click to put it into the prompt';
		row.addEventListener('click', function () {
			if (scripting.prompt && !window.getSelection().toString()) {
				scripting.prompt.setValue(item.code);
				scripting.historyIndex = scripting.history.length;
				focusPrompt();
			}
		});
		if (scripting.monaco) {
			scripting.monaco.editor.colorize(shown, 'typescript', { tabSize: 2 }).then(function (html) {
				source.innerHTML = html;
			}, function () {
			});
		}
	} else if (item.kind === 'result') {
		row = el('div', 'crow crow-result' + (item.ok ? '' : ' lvl-error'));
		row.appendChild(span('crow-mark', '\u2039'));
		const body = span('crow-body');
		if (item.tree) {
			body.appendChild(treeNode(item.tree, null));
		} else {
			body.appendChild(el('pre', 'crow-text', item.text));
		}
		row.appendChild(body);
	} else {
		row = el('div', 'crow lvl-' + item.level);
		row.appendChild(span('crow-mark', (item.level === 'info') ? '' : (item.level === 'warning') ? '!' : '\u00d7'));
		row.appendChild(lineContent(item));
	}
	const time = span('crow-time', logTime(item.time));
	time.title = new Date(item.time).toLocaleString();
	row.appendChild(time);
	item.crow = row;
	return row;
}

function consoleEmpty(text) {
	els.consoleOut.appendChild(el('div', 'log-empty ui', text));
}

function renderConsole() {
	const box = els.consoleOut;
	box.textContent = '';
	for (const line of scripting.logs.get(scripting.target) || []) {
		line.crow = null;
	}
	if (!scripting.logs.get(scripting.target)) {
		consoleEmpty('Loading the log\u2026');
	}
	const fragment = document.createDocumentFragment();
	for (const item of consoleItems()) {
		item.crow = null;
		if (consoleVisible(item)) {
			fragment.appendChild(consoleRow(item));
		}
	}
	box.appendChild(fragment);
	els.consoleFollow.hidden = scripting.consoleFollow;
	if (scripting.consoleFollow) {
		box.scrollTop = box.scrollHeight;
	}
}

function scheduleConsoleScroll() {
	if (!scripting.consoleFrame) {
		scripting.consoleFrame = requestAnimationFrame(function () {
			scripting.consoleFrame = 0;
			if (scripting.consoleFollow) {
				els.consoleOut.scrollTop = els.consoleOut.scrollHeight;
			}
		});
	}
}

function appendConsoleItem(item) {
	if (!consoleVisible(item)) {
		return;
	}
	const empty = els.consoleOut.querySelector('.log-empty');
	if (empty && scripting.logs.get(scripting.target)) {
		empty.remove();
	}
	els.consoleOut.appendChild(consoleRow(item));
	if (scripting.consoleFollow) {
		scheduleConsoleScroll();
	}
}

function setConsoleLevel(level) {
	scripting.consoleLevel = level;
	for (const button of els.consoleLevels.children) {
		button.classList.toggle('on', Number(button.dataset.level) === level);
	}
	renderConsole();
}

function setTarget(target) {
	scripting.target = target;
	els.replTarget.value = target;
	scripting.consoleFollow = true;
	ensureLog(target);
	if (!scripting.selected) {
		renderConsole();
	}
}

function clearConsole() {
	const target = scripting.target;
	scripting.cleared.set(target, Date.now());
	scripting.repl = scripting.repl.filter(function (item) {
		return item.target !== target;
	});
	renderConsole();
	focusPrompt();
}

function runCode(code) {
	if (!code.trim()) {
		return false;
	}
	const seq = ++scripting.seq;
	const target = scripting.target;
	scripting.pending.set(seq, target);
	post({ event: 'repl-eval', seq: seq, target: target, code: code });
	scripting.consoleFollow = true;
	pushReplItem(replItem('input', target, { code: code, lower: code.toLowerCase() }));
	return true;
}

function runPlayground() {
	const editor = scripting.editor;
	if (!editor) {
		return;
	}
	const model = editor.getModel();
	const selection = editor.getSelection();
	const code = (selection && !selection.isEmpty()) ? model.getValueInRange(selection) : model.getValue();
	runCode(code);
}

function runPrompt() {
	const prompt = scripting.prompt;
	if (!prompt) {
		return;
	}
	const code = prompt.getValue();
	if (runCode(code)) {
		pushReplHistory(code);
		prompt.setValue('');
	}
}

function replResult(data) {
	const seq = Number(data && data.seq);
	if (!scripting.pending.has(seq)) {
		return;
	}
	const target = scripting.pending.get(seq);
	scripting.pending.delete(seq);
	const text = String(data.text || '');
	pushReplItem(replItem('result', target, {
		ok: !!data.ok,
		text: text,
		lower: text.toLowerCase(),
		tree: Array.isArray(data.tree) ? data.tree : null,
	}));
}

function setPromptText(text, atStart) {
	const prompt = scripting.prompt;
	if (scripting.plain) {
		prompt.setValue(text);
		return;
	}
	const model = prompt.getModel();
	model.setValue(text);
	const line = atStart ? 1 : model.getLineCount();
	prompt.setPosition({ lineNumber: line, column: model.getLineMaxColumn(line) });
	prompt.revealPosition(prompt.getPosition());
}

function walkReplHistory(delta) {
	const list = scripting.history;
	const index = scripting.historyIndex + delta;
	if (index < 0 || index > list.length) {
		return false;
	}
	if (scripting.historyIndex >= list.length) {
		scripting.draft = scripting.prompt.getValue();
	}
	scripting.historyIndex = index;
	setPromptText((index === list.length) ? scripting.draft : list[index], delta < 0);
	return true;
}

function fitPrompt() {
	const prompt = scripting.prompt;
	if (prompt) {
		const max = Math.max(28, Math.floor(els.playConsole.clientHeight * 0.4));
		els.promptEditor.style.height = Math.min(Math.max(prompt.getContentHeight(), 28), max) + 'px';
	}
}

function monacoFailed(error) {
	scripting.loading = false;
	els.playStatus.hidden = false;
	els.playStatus.classList.add('failed');
	els.playStatus.textContent = uiText('Could not load the editor.')
		+ (error && error.message ? '\n' + error.message : '');
}

function cssColor(name) {
	return getComputedStyle(document.documentElement).getPropertyValue(name).trim();
}

function hexColor(value, fallback) {
	if (!scripting.colors) {
		scripting.colors = document.createElement('canvas').getContext('2d');
	}
	const context = scripting.colors;
	context.fillStyle = fallback;
	if (value) {
		context.fillStyle = value;
	}
	const parsed = String(context.fillStyle);
	if (parsed[0] === '#') {
		return parsed;
	}
	const parts = /rgba?\(([^)]*)\)/.exec(parsed);
	if (!parts) {
		return fallback;
	}
	const numbers = parts[1].split(',').map(function (part) {
		return parseFloat(part);
	});
	const hex = function (number) {
		return Math.round(Math.min(Math.max(number, 0), 255)).toString(16).padStart(2, '0');
	};
	const alpha = (numbers.length > 3) ? numbers[3] : 1;
	return '#' + hex(numbers[0]) + hex(numbers[1]) + hex(numbers[2]) + (alpha < 1 ? hex(alpha * 255) : '');
}

function applyMonacoTheme() {
	const monaco = scripting.monaco;
	if (!monaco) {
		return;
	}
	const dark = (document.documentElement.dataset.theme === 'dark');
	const color = function (name, fallback) {
		return hexColor(cssColor(name), fallback);
	};
	const solid = function (value) {
		return value.slice(0, 7);
	};
	const token = function (value) {
		return value.slice(1, 7);
	};
	const page = color('--bg', dark ? '#1e1e1e' : '#ffffff');
	const text = color('--text', dark ? '#ffffff' : '#000000');
	const dim = color('--dim', '#808080');
	const accent = color('--accent', '#3a8ee6');
	const error = color('--attention', '#e53935');
	const over = color('--bg-over', page);
	const border = color('--border', dim);
	const activeBg = color('--active-bg', accent);
	const activeFg = color('--active-fg', '#ffffff');
	const warning = color('--syntax-invisible', '#e0af68');
	const thumb = color('--td-scroll-bar-bg', dim);
	const thumbOver = color('--td-scroll-bar-bg-over', thumb);
	monaco.editor.defineTheme('tele', {
		base: dark ? 'vs-dark' : 'vs',
		inherit: true,
		rules: [
			{ token: '', foreground: token(text) },
			{ token: 'identifier', foreground: token(text) },
			{ token: 'comment', foreground: token(dim), fontStyle: 'italic' },
			{ token: 'keyword', foreground: token(color('--syntax-bool', accent)) },
			{ token: 'string', foreground: token(color('--syntax-type', text)) },
			{ token: 'string.escape', foreground: token(color('--syntax-invisible', text)) },
			{ token: 'regexp', foreground: token(color('--syntax-invisible', text)) },
			{ token: 'number', foreground: token(color('--syntax-number', text)) },
			{ token: 'type', foreground: token(color('--syntax-key', accent)) },
			{ token: 'type.identifier', foreground: token(color('--syntax-key', accent)) },
			{ token: 'delimiter', foreground: token(dim) },
		],
		colors: {
			'focusBorder': solid(accent),
			'foreground': solid(text),
			'editor.background': '#00000000',
			'editor.foreground': solid(text),
			'editorCursor.foreground': solid(text),
			'editor.lineHighlightBackground': '#00000000',
			'editor.lineHighlightBorder': '#00000000',
			'editor.selectionBackground': solid(accent) + '40',
			'editor.inactiveSelectionBackground': solid(accent) + '26',
			'editor.selectionHighlightBackground': solid(accent) + '1f',
			'editor.wordHighlightBackground': solid(accent) + '1f',
			'editor.findMatchHighlightBackground': solid(warning) + '40',
			'editorLineNumber.foreground': solid(dim),
			'editorBracketMatch.background': solid(accent) + '26',
			'editorBracketMatch.border': '#00000000',
			'editorError.foreground': solid(error),
			'editorWarning.foreground': solid(warning),
			'editorWidget.background': page,
			'editorWidget.foreground': solid(text),
			'editorWidget.border': solid(border),
			'editorSuggestWidget.background': page,
			'editorSuggestWidget.border': solid(border),
			'editorSuggestWidget.foreground': solid(text),
			'editorSuggestWidget.highlightForeground': solid(accent),
			'editorSuggestWidget.focusHighlightForeground': solid(activeFg),
			'editorSuggestWidget.selectedBackground': solid(activeBg),
			'editorSuggestWidget.selectedForeground': solid(activeFg),
			'editorSuggestWidget.selectedIconForeground': solid(activeFg),
			'editorHoverWidget.background': page,
			'editorHoverWidget.foreground': solid(text),
			'editorHoverWidget.border': solid(border),
			'list.hoverBackground': over,
			'list.activeSelectionBackground': solid(activeBg),
			'list.activeSelectionForeground': solid(activeFg),
			'list.highlightForeground': solid(accent),
			'textLink.foreground': solid(accent),
			'textCodeBlock.background': over,
			'scrollbarSlider.background': thumb,
			'scrollbarSlider.hoverBackground': thumbOver,
			'scrollbarSlider.activeBackground': thumbOver,
			'scrollbar.shadow': '#00000000',
			'widget.shadow': '#00000033',
		},
	});
	monaco.editor.setTheme('tele');
}

function loadMonaco() {
	if (scripting.loading || scripting.monaco || scripting.plain) {
		return;
	}
	scripting.loading = true;
	els.playStatus.hidden = false;
	els.playStatus.classList.remove('failed');
	els.playStatus.textContent = uiText('Loading the editor\u2026');
	const base = new URL('monaco/', location.href).href;
	window.MonacoEnvironment = {
		getWorkerUrl: function () {
			return 'data:text/javascript;charset=utf-8,' + encodeURIComponent(
				'self.MonacoEnvironment = { baseUrl: ' + JSON.stringify(base) + ' };\n'
				+ 'importScripts(' + JSON.stringify(base + 'vs/base/worker/workerMain.js') + ');\n');
		},
	};
	const loader = document.createElement('script');
	loader.src = base + 'vs/loader.js';
	loader.onload = function () {
		window.require.config({ paths: { vs: base + 'vs' } });
		window.require(['vs/editor/editor.main'], function () {
			setupMonaco(window.monaco);
		}, monacoFailed);
	};
	loader.onerror = setupPlainEditors;
	document.head.appendChild(loader);
}

function plainEditor(host, value, label) {
	const field = el('textarea', 'plain-editor');
	field.value = value;
	field.spellcheck = false;
	field.setAttribute('autocapitalize', 'off');
	field.setAttribute('autocomplete', 'off');
	field.setAttribute('autocorrect', 'off');
	field.setAttribute('aria-label', label);
	host.appendChild(field);
	field.addEventListener('beforeinput', function (e) {
		const typed = e.isComposing ? '' : (e.data || '');
		const plain = typed.replace(/[\u2018\u2019]/g, "'").replace(/[\u201c\u201d]/g, '"')
			.replace(/[\u2013\u2014]/g, '--').replace(/\u2026/g, '...');
		if (plain !== typed) {
			e.preventDefault();
			field.setRangeText(plain, field.selectionStart, field.selectionEnd, 'end');
			field.dispatchEvent(new Event('input'));
		}
	});
	const setValue = function (text) {
		field.value = text;
		field.dispatchEvent(new Event('input'));
	};
	return {
		field: field,
		getValue: function () { return field.value; },
		setValue: setValue,
		focus: function () { field.focus(); },
		getSelection: function () {
			const selected = field.value.slice(field.selectionStart, field.selectionEnd);
			return { isEmpty: function () { return !selected; }, text: selected };
		},
		getContentHeight: function () {
			field.style.height = '0';
			const height = field.scrollHeight;
			field.style.height = '';
			return height;
		},
		getModel: function () {
			return {
				getValue: function () { return field.value; },
				getValueInRange: function (range) { return range.text; },
			};
		},
	};
}

function setupPlainEditors() {
	scripting.loading = false;
	scripting.plain = true;
	els.playStatus.hidden = true;
	const stored = loadStored('playground', null);
	const editor = plainEditor(els.playEditor,
		(typeof stored === 'string') ? stored : kDefaultPlayground, 'Playground');
	const prompt = plainEditor(els.promptEditor, '', 'Console prompt');
	prompt.field.rows = 1;
	prompt.field.setAttribute('enterkeyhint', 'go');
	scripting.editor = editor;
	scripting.prompt = prompt;
	editor.field.addEventListener('input', function () {
		clearTimeout(scripting.saveTimer);
		scripting.saveTimer = setTimeout(function () {
			store('playground', editor.getValue());
		}, 400);
	});
	prompt.field.addEventListener('input', fitPrompt);
	prompt.field.addEventListener('focus', function () {
		els.consolePrompt.classList.add('focused');
	});
	prompt.field.addEventListener('blur', function () {
		els.consolePrompt.classList.remove('focused');
	});
	prompt.field.addEventListener('keydown', function (e) {
		const up = (e.key === 'ArrowUp');
		if (e.key === 'Enter' && !e.shiftKey && !e.isComposing) {
			e.preventDefault();
			e.stopPropagation();
			runPrompt();
		} else if ((up || e.key === 'ArrowDown') && prompt.getValue().indexOf('\n') < 0) {
			e.preventDefault();
			walkReplHistory(up ? -1 : 1);
		}
	});
	fitPrompt();
	if (!els.scripts.hidden && !scripting.selected) {
		renderConsole();
	}
}

function setupMonaco(monaco) {
	scripting.loading = false;
	scripting.monaco = monaco;
	const typescript = monaco.languages.typescript;
	const defaults = typescript.typescriptDefaults;
	defaults.setCompilerOptions({
		target: typescript.ScriptTarget.ESNext,
		module: typescript.ModuleKind.ESNext,
		moduleResolution: typescript.ModuleResolutionKind.NodeJs,
		lib: ['esnext'],
		strict: true,
		allowNonTsExtensions: true,
		noEmit: true,
		moduleDetection: 3,
	});
	defaults.setDiagnosticsOptions({
		noSemanticValidation: false,
		noSyntaxValidation: false,
		diagnosticCodesToIgnore: [1375, 1378, 6133, 6192, 6196, 6198],
	});
	defaults.setEagerModelSync(true);
	defaults.addExtraLib('declare const tg: import(\'tele\').Tg\n', 'file:///tg.d.ts');
	fetch('scripts/tele.d.ts', { cache: 'no-store' }).then(function (response) {
		if (!response.ok) {
			throw new Error(String(response.status));
		}
		return response.text();
	}).then(function (text) {
		defaults.addExtraLib(text, 'file:///tele.d.ts');
	}).catch(function () {
		flash(uiText('Could not load the script typings.'), 3000);
	});
	applyMonacoTheme();
	els.playStatus.hidden = true;
	const common = {
		theme: 'tele',
		automaticLayout: true,
		fixedOverflowWidgets: true,
		minimap: { enabled: false },
		glyphMargin: false,
		folding: false,
		overviewRulerLanes: 0,
		overviewRulerBorder: false,
		hideCursorInOverviewRuler: true,
		scrollBeyondLastLine: false,
		stickyScroll: { enabled: false },
		tabSize: 2,
		fontFamily: cssColor('--mono') || 'monospace',
		fontSize: 13,
		lineHeight: 20,
	};
	const stored = loadStored('playground', null);
	const editor = monaco.editor.create(els.playEditor, Object.assign({}, common, {
		model: monaco.editor.createModel((typeof stored === 'string') ? stored : kDefaultPlayground, 'typescript',
			monaco.Uri.parse('file:///playground.ts')),
		lineNumbers: 'on',
		lineNumbersMinChars: 3,
		lineDecorationsWidth: 8,
		renderLineHighlight: 'line',
		padding: { top: 8, bottom: 8 },
		scrollbar: { verticalScrollbarSize: 10, horizontalScrollbarSize: 10 },
		ariaLabel: 'Playground',
	}));
	const prompt = monaco.editor.create(els.promptEditor, Object.assign({}, common, {
		model: monaco.editor.createModel('', 'typescript', monaco.Uri.parse('file:///prompt.ts')),
		lineNumbers: 'off',
		lineNumbersMinChars: 0,
		lineDecorationsWidth: 0,
		renderLineHighlight: 'none',
		wordWrap: 'on',
		padding: { top: 4, bottom: 4 },
		scrollbar: { alwaysConsumeMouseWheel: false, verticalScrollbarSize: 8, horizontal: 'hidden' },
		ariaLabel: 'Console prompt',
	}));
	scripting.editor = editor;
	scripting.prompt = prompt;
	editor.getModel().setEOL(monaco.editor.EndOfLineSequence.LF);
	prompt.getModel().setEOL(monaco.editor.EndOfLineSequence.LF);
	editor.createContextKey('telePlayground', true);
	prompt.createContextKey('telePrompt', true);
	const KeyMod = monaco.KeyMod;
	const KeyCode = monaco.KeyCode;
	editor.addCommand(KeyMod.CtrlCmd | KeyCode.Enter, runPlayground, 'telePlayground');
	const idle = 'telePrompt && !suggestWidgetVisible';
	prompt.addCommand(KeyCode.Enter, runPrompt, idle);
	prompt.addCommand(KeyMod.CtrlCmd | KeyCode.Enter, runPrompt, 'telePrompt');
	prompt.addCommand(KeyMod.Shift | KeyCode.Enter, function () {
		prompt.trigger('keyboard', 'type', { text: '\n' });
	}, idle);
	prompt.addCommand(KeyCode.UpArrow, function () {
		if (prompt.getPosition().lineNumber > 1 || !walkReplHistory(-1)) {
			prompt.trigger('keyboard', 'cursorUp', null);
		}
	}, idle + ' && !parameterHintsVisible');
	prompt.addCommand(KeyCode.DownArrow, function () {
		if (prompt.getPosition().lineNumber < prompt.getModel().getLineCount() || !walkReplHistory(1)) {
			prompt.trigger('keyboard', 'cursorDown', null);
		}
	}, idle + ' && !parameterHintsVisible');
	editor.onDidChangeModelContent(function () {
		clearTimeout(scripting.saveTimer);
		scripting.saveTimer = setTimeout(function () {
			store('playground', editor.getValue());
		}, 400);
	});
	prompt.onDidContentSizeChange(fitPrompt);
	prompt.onDidFocusEditorWidget(function () {
		els.consolePrompt.classList.add('focused');
	});
	prompt.onDidBlurEditorWidget(function () {
		els.consolePrompt.classList.remove('focused');
	});
	fitPrompt();
	if (!els.scripts.hidden && !scripting.selected) {
		focusPrompt();
		renderConsole();
	}
}

function bindScripts() {
	els.tabRequests.addEventListener('click', function () {
		setTab('requests');
	});
	els.tabScripts.addEventListener('click', function () {
		setTab('scripts');
	});
	els.scriptsFolder.addEventListener('click', openScriptsFolder);
	for (const button of els.logLevels.children) {
		button.addEventListener('click', function () {
			setLogLevel(Number(button.dataset.level));
		});
	}
	for (const button of els.consoleLevels.children) {
		button.addEventListener('click', function () {
			setConsoleLevel(Number(button.dataset.level));
		});
	}
	els.logSearch.addEventListener('input', function () {
		scripting.search = els.logSearch.value.toLowerCase();
		renderLog();
	});
	els.consoleFilter.addEventListener('input', function () {
		scripting.consoleSearch = els.consoleFilter.value.toLowerCase();
		renderConsole();
	});
	const bindFollow = function (box, button, key) {
		box.addEventListener('scroll', function () {
			scripting[key] = (box.scrollTop + box.clientHeight >= box.scrollHeight - 8);
			button.hidden = scripting[key];
		});
		button.addEventListener('click', function () {
			scripting[key] = true;
			button.hidden = true;
			box.scrollTop = box.scrollHeight;
		});
	};
	bindFollow(els.log, els.logFollow, 'follow');
	bindFollow(els.consoleOut, els.consoleFollow, 'consoleFollow');
	els.logCopy.addEventListener('click', copyLog);
	els.replTarget.addEventListener('change', function () {
		setTarget(els.replTarget.value);
		focusPrompt();
	});
	els.playRun.addEventListener('click', runPlayground);
	els.consoleClear.addEventListener('click', clearConsole);
	els.consolePrompt.addEventListener('mousedown', function (e) {
		if (e.target === els.consolePrompt) {
			e.preventDefault();
			focusPrompt();
		}
	});
	const split = Number(loadStored('playSplit', 0));
	if (split > 0.1 && split < 0.9) {
		els.playEditorPane.style.flexBasis = (split * 100).toFixed(2) + '%';
	}
	const history = loadStored('replHistory', []);
	scripting.history = Array.isArray(history) ? history.filter(function (item) {
		return typeof item === 'string';
	}).slice(-kReplHistoryLimit) : [];
	scripting.historyIndex = scripting.history.length;
	const selected = loadStored('script', '');
	scripting.selected = (typeof selected === 'string') ? selected : '';
}

function onScriptsKey(e, command, close) {
	const key = e.key;
	const code = e.code;
	const play = !scripting.selected;
	if (close) {
		post({ event: 'close' });
	} else if (e.defaultPrevented) {
		return;
	} else if (command && play && (key === 'Enter' || code === 'NumpadEnter')) {
		runPlayground();
	} else if (command && (code === 'KeyL' || key === 'l' || key === 'L')) {
		if (!play) {
			selectScript('');
		}
		focusPrompt();
	} else if (command && !e.shiftKey && (code === 'KeyF' || key === 'f' || key === 'F')) {
		const input = play ? els.consoleFilter : els.logSearch;
		input.focus();
		input.select();
	} else if (key === 'Escape' && document.activeElement === els.logSearch && els.logSearch.value) {
		els.logSearch.value = '';
		scripting.search = '';
		renderLog();
	} else if (key === 'Escape' && document.activeElement === els.consoleFilter && els.consoleFilter.value) {
		els.consoleFilter.value = '';
		scripting.consoleSearch = '';
		renderConsole();
	} else {
		return;
	}
	e.preventDefault();
}

function init() {
	for (const id of ['send', 'cancel', 'history-list', 'history-empty', 'history-clear', 'work', 'editor',
		'text-pane', 'form-pane', 'input', 'method', 'form', 'hint', 'error', 'hsplit', 'pending', 'output', 'popup',
		'confirm', 'confirm-text', 'confirm-ok', 'confirm-cancel', 'mode-text', 'mode-json', 'mode-form', 'check',
		'help', 'help-panel', 'help-box', 'highlight', 'format', 'main', 'scripts', 'tab-requests', 'tab-scripts',
		'scripts-folder', 'script-list', 'script-pane', 'script-head', 'script-details', 'log-levels', 'log-search',
		'log-count', 'log-copy', 'log', 'log-follow', 'play', 'play-editor-pane', 'play-run', 'play-editor',
		'play-status', 'vsplit', 'play-console', 'repl-target', 'console-clear', 'console-filter', 'console-levels',
		'console-out', 'console-follow', 'console-prompt', 'prompt-editor']) {
		const key = id.replace(/-(\w)/g, function (all, letter) {
			return letter.toUpperCase();
		});
		els[id.startsWith('mode-') ? id : key] = document.getElementById(id);
	}
	els.flash = el('div', 'flash ui');
	document.body.appendChild(els.flash);
	applyTheme();
	bindSplit();
	bindEditor();
	bindHighlight();
	bindScripts();
	for (const mode of ['text', 'json', 'form']) {
		els['mode-' + mode].addEventListener('click', function () {
			setMode(mode);
		});
	}
	els.send.addEventListener('click', send);
	els.format.addEventListener('click', formatInput);
	els.help.addEventListener('click', function () {
		hidePopup();
		toggleHelp(!helpShown());
	});
	els.helpPanel.addEventListener('click', function (e) {
		if (e.target === els.helpPanel) {
			toggleHelp(false);
		}
	});
	els.cancel.addEventListener('click', cancel);
	els.historyClear.addEventListener('click', function () {
		showModal('clear', 0, 'Clear the whole request history?', 'Clear', true);
	});
	els.confirmOk.addEventListener('click', modalOk);
	els.confirmCancel.addEventListener('click', modalCancel);
	els.confirm.addEventListener('click', function (e) {
		if (e.target === els.confirm) {
			modalCancel();
		}
	});
	document.addEventListener('keydown', onKey);
	window.addEventListener('resize', hidePopup);
	updateModeUi();
	formRender(null);
	renderPending();
	renderHistory();
	renderPlaceholder();
	updateHint();
	fetchJson('schema.json').then(function (data) {
		loadSchema(data);
		renderPlaceholder();
		updateHint();
	}).catch(function () {
		state.schemaFailed = true;
		renderPending();
		renderPlaceholder();
	});
	fetchJson('history/' + (++state.nonce) + '.json').then(function (list) {
		state.history = Array.isArray(list) ? list : [];
		renderHistory();
	}).catch(function () {
	});
	loadPeers();
	if (loadStored('tab', 'requests') === 'scripts') {
		setTab('scripts');
	} else {
		focusEditor();
	}
}

window.MtpConsole = {
	status: function (data) {
		const pending = state.pending;
		if (pending && data && data.id === pending.id) {
			pending.status = String(data.text || '');
			renderPending();
		}
	},
	confirm: function (data) {
		const pending = state.pending;
		if (pending && data && data.id === pending.id) {
			showModal('send', data.id, String(data.text || ''), 'Send', false);
		}
	},
	done: function (data) {
		const pending = state.pending;
		if (!pending || !data || data.id !== pending.id) {
			return;
		}
		stopPending();
		renderResult(data.id, data.method || pending.method, data);
	},
	history: function (list) {
		state.history = Array.isArray(list) ? list : [];
		if (els.historyList) {
			renderHistory();
			loadPeers();
		}
	},
	flash: function (data) {
		if (els.flash) {
			flash(String(data && data.text || ''), 5000);
		}
	},
	updateStyles: function (styles) {
		document.documentElement.setAttribute('style', styles);
		applyTheme();
		applyMonacoTheme();
	},
	focus: function () {
		if (state.tab === 'scripts') {
			focusPrompt();
		} else if (els.input) {
			focusEditor();
		}
	},
	scripts: function (data) {
		if (!els.scriptList || !data) {
			return;
		}
		scripting.folder = String(data.folder || '');
		scripting.list = (Array.isArray(data.list) ? data.list : []).map(normalizeScript);
		for (const id of Array.from(scripting.logs.keys())) {
			if (id && !findScript(id)) {
				scripting.logs.delete(id);
			}
		}
		const target = scripting.target;
		renderScriptList();
		renderTargets();
		if (scripting.selected && !findScript(scripting.selected)) {
			selectScript('');
		} else if (target !== scripting.target) {
			setTarget(scripting.target);
		} else if (scripting.selected) {
			renderScriptHead();
		}
	},
	scriptLog: function (data) {
		if (!els.log || !data) {
			return;
		}
		const id = String(data.id || '');
		const lines = (Array.isArray(data.lines) ? data.lines : []).slice(-kLogLimit).map(normalizeLine);
		scripting.logs.set(id, lines);
		if (els.scripts.hidden) {
			return;
		} else if (scripting.selected && id === scripting.selected) {
			renderLog();
		} else if (!scripting.selected && id === scripting.target) {
			renderConsole();
		}
	},
	scriptLogAppend: function (data) {
		if (els.log && data && data.line) {
			appendLogLine(String(data.id || ''), data.line);
		}
	},
	replResult: function (data) {
		if (els.consoleOut) {
			replResult(data);
		}
	},
};

document.addEventListener('DOMContentLoaded', init);
})();
