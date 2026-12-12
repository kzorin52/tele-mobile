(() => {
	const ALGORITHMS = [
		'AES-GCM', 'AES-CBC', 'AES-CTR', 'AES-KW', 'HMAC', 'PBKDF2', 'HKDF',
		'ECDH', 'ECDSA', 'Ed25519', 'X25519', 'RSA-OAEP', 'RSASSA-PKCS1-v1_5', 'RSA-PSS',
	];
	const CANONICAL = new Map(ALGORITHMS.map((name) => [name.toUpperCase(), name]));
	const HASHES = ['SHA-1', 'SHA-256', 'SHA-384', 'SHA-512'];
	const BLOCK_BITS = { 'SHA-1': 512, 'SHA-256': 512, 'SHA-384': 1024, 'SHA-512': 1024 };
	const USAGES = ['encrypt', 'decrypt', 'sign', 'verify', 'deriveKey', 'deriveBits', 'wrapKey', 'unwrapKey'];
	const FORMATS = ['raw', 'spki', 'pkcs8', 'jwk'];
	const CURVES = ['P-256', 'P-384', 'P-521'];
	const TAG_LENGTHS = [32, 64, 96, 104, 112, 120, 128];
	const KIND = {
		'AES-GCM': 'secret', 'AES-CBC': 'secret', 'AES-CTR': 'secret', 'AES-KW': 'secret',
		HMAC: 'secret', PBKDF2: 'secret', HKDF: 'secret',
		ECDH: 'EC', ECDSA: 'EC', Ed25519: 'Ed25519', X25519: 'X25519',
		'RSA-OAEP': 'RSA', 'RSASSA-PKCS1-v1_5': 'RSA', 'RSA-PSS': 'RSA',
	};
	const KTY = { secret: 'oct', RSA: 'RSA', EC: 'EC', Ed25519: 'OKP', X25519: 'OKP' };
	const AES_SUFFIX = { 'AES-GCM': 'GCM', 'AES-CBC': 'CBC', 'AES-CTR': 'CTR', 'AES-KW': 'KW' };
	const ES_ALG = { 'P-256': 'ES256', 'P-384': 'ES384', 'P-521': 'ES512' };
	const SIGNERS = ['HMAC', 'ECDSA', 'Ed25519', 'RSASSA-PKCS1-v1_5', 'RSA-PSS'];
	const OPERATIONS = {
		encrypt: ['AES-GCM', 'AES-CBC', 'AES-CTR', 'RSA-OAEP'],
		sign: SIGNERS,
		deriveBits: ['PBKDF2', 'HKDF', 'ECDH', 'X25519'],
		wrapKey: ['AES-GCM', 'AES-CBC', 'AES-CTR', 'AES-KW', 'RSA-OAEP'],
		generateKey: ALGORITHMS.filter((name) => name !== 'PBKDF2' && name !== 'HKDF'),
		importKey: ALGORITHMS,
	};
	const ENCRYPTERS = { secret: ['encrypt', 'decrypt', 'wrapKey', 'unwrapKey'] };
	const SIGNER_USAGES = { public: ['verify'], private: ['sign'] };
	const AGREEMENT_USAGES = { public: [], private: ['deriveKey', 'deriveBits'] };
	const ALLOWED = {
		'AES-GCM': ENCRYPTERS,
		'AES-CBC': ENCRYPTERS,
		'AES-CTR': ENCRYPTERS,
		'AES-KW': { secret: ['wrapKey', 'unwrapKey'] },
		HMAC: { secret: ['sign', 'verify'] },
		PBKDF2: { secret: ['deriveKey', 'deriveBits'] },
		HKDF: { secret: ['deriveKey', 'deriveBits'] },
		ECDH: AGREEMENT_USAGES,
		X25519: AGREEMENT_USAGES,
		ECDSA: SIGNER_USAGES,
		Ed25519: SIGNER_USAGES,
		'RSASSA-PKCS1-v1_5': SIGNER_USAGES,
		'RSA-PSS': SIGNER_USAGES,
		'RSA-OAEP': { public: ['encrypt', 'wrapKey'], private: ['decrypt', 'unwrapKey'] },
	};
	const JWK_FIELDS = {
		RSA: [['n', 'e'], ['n', 'e', 'd', 'p', 'q', 'dp', 'dq', 'qi']],
		EC: [['x', 'y'], ['x', 'y', 'd']],
		Ed25519: [['x'], ['x', 'd']],
		X25519: [['x'], ['x', 'd']],
	};

	let natives = null;
	const slots = new WeakMap();
	const token = Symbol('tele crypto');

	const fail = (name, message) => new DOMException(message, name);

	const bytesOf = (input, what) => {
		if (ArrayBuffer.isView(input)) {
			return new Uint8Array(input.buffer, input.byteOffset, input.byteLength);
		} else if (input instanceof ArrayBuffer
			|| (typeof SharedArrayBuffer !== 'undefined' && input instanceof SharedArrayBuffer)) {
			return new Uint8Array(input);
		}
		throw new TypeError(`${what} must be an ArrayBuffer or an ArrayBufferView`);
	};

	const toBase64Url = (bytes) => new Uint8Array(bytes).toBase64({ alphabet: 'base64url', omitPadding: true });

	const fromBase64Url = (value, field) => {
		if (typeof value !== 'string') {
			throw fail('DataError', `the jwk has no ${field}`);
		}
		try {
			return Uint8Array.fromBase64(value, { alphabet: 'base64url' });
		} catch {
			throw fail('DataError', `the jwk ${field} is not base64url`);
		}
	};

	const hashOf = (value) => {
		const name = String((typeof value === 'string') ? value : value?.name).toUpperCase();
		if (!HASHES.includes(name)) {
			throw new TypeError('the hash is SHA-1, SHA-256, SHA-384 or SHA-512');
		}
		return name;
	};

	const normalize = (operation, algorithm) => {
		const given = (typeof algorithm === 'string') ? { name: algorithm } : algorithm;
		if (given === null || typeof given !== 'object' || typeof given.name !== 'string') {
			throw new TypeError('an algorithm is a name or an object with a name');
		}
		const name = CANONICAL.get(given.name.toUpperCase());
		if (!name) {
			throw fail('NotSupportedError', `the algorithm ${given.name} is not supported`);
		} else if (!OPERATIONS[operation].includes(name)) {
			throw fail('NotSupportedError', `${name} doesn't support ${operation}`);
		}
		return { ...given, name };
	};

	const slotOf = (key, method) => {
		const slot = slots.get(key);
		if (!slot) {
			throw new TypeError(method
				? `crypto.subtle.${method} needs a CryptoKey`
				: 'Illegal invocation');
		}
		return slot;
	};

	const useKey = (key, name, usage, method) => {
		const slot = slotOf(key, method);
		if (slot.algorithm.name !== name) {
			throw fail('InvalidAccessError', `the key is a ${slot.algorithm.name} key, not ${name}`);
		} else if (!slot.usages.includes(usage)) {
			throw fail('InvalidAccessError', `the key's usages don't include ${usage}`);
		}
		return slot;
	};

	const usagesOf = (name, types, usages) => {
		if (usages === null || typeof usages !== 'object' || typeof usages[Symbol.iterator] !== 'function') {
			throw new TypeError('usages must be an array of key usages');
		}
		const list = [...usages].map(String);
		const allowed = types.flatMap((type) => ALLOWED[name][type] ?? []);
		for (const usage of list) {
			if (!USAGES.includes(usage)) {
				throw new TypeError(`${usage} is not a key usage`);
			} else if (!allowed.includes(usage)) {
				throw fail('SyntaxError', `${usage} is not a usage of ${name} ${types.join('/')} keys`);
			}
		}
		return USAGES.filter((usage) => list.includes(usage));
	};

	const needUsages = (list) => {
		if (list.length === 0) {
			throw fail('SyntaxError', 'secret and private keys need at least one usage');
		}
	};

	class CryptoKey {
		constructor(given) {
			if (given !== token) {
				throw new TypeError('Illegal constructor');
			}
		}

		get type() {
			return slotOf(this).type;
		}

		get extractable() {
			return slotOf(this).extractable;
		}

		get algorithm() {
			return slotOf(this).algorithm;
		}

		get usages() {
			return slotOf(this).usages;
		}
	}
	Object.defineProperty(CryptoKey.prototype, Symbol.toStringTag, {
		value: 'CryptoKey',
		configurable: true,
	});

	const freezeAlgorithm = (algorithm) => {
		if (algorithm.hash) {
			Object.freeze(algorithm.hash);
		}
		return Object.freeze(algorithm);
	};

	const makeKey = (handle, type, extractable, algorithm, usages) => {
		const key = new CryptoKey(token);
		slots.set(key, {
			handle,
			type,
			extractable: Boolean(extractable),
			algorithm: freezeAlgorithm(algorithm),
			usages: Object.freeze([...usages]),
		});
		return key;
	};

	const copyAlgorithm = (algorithm) => ({
		...algorithm,
		...(algorithm.hash ? { hash: { name: algorithm.hash.name } } : {}),
		...(algorithm.publicExponent ? { publicExponent: algorithm.publicExponent.slice() } : {}),
	});

	const checkJwk = (jwk, kty, usages, extractable, use) => {
		if (jwk.kty !== kty) {
			throw fail('DataError', `the jwk kty must be ${kty}`);
		} else if (usages.length && jwk.use !== undefined && jwk.use !== use) {
			throw fail('DataError', `the jwk use must be ${use}`);
		} else if (jwk.key_ops !== undefined
			&& (!Array.isArray(jwk.key_ops) || usages.some((usage) => !jwk.key_ops.includes(usage)))) {
			throw fail('DataError', "the jwk key_ops don't allow these usages");
		} else if (jwk.ext === false && extractable) {
			throw fail('DataError', 'the jwk is not extractable');
		}
	};

	const rsaAlg = (name, hash) => {
		const bits = hash.slice(4);
		return (name === 'RSASSA-PKCS1-v1_5')
			? `RS${bits}`
			: (name === 'RSA-PSS')
			? `PS${bits}`
			: (hash === 'SHA-1')
			? 'RSA-OAEP'
			: `RSA-OAEP-${bits}`;
	};

	const secretAlg = (algorithm, bytes) => (algorithm.name === 'HMAC')
		? `HS${algorithm.hash.name.slice(4)}`
		: `A${bytes * 8}${AES_SUFFIX[algorithm.name]}`;

	const importSecret = async (format, data, jwk, params, extractable, usages) => {
		const { name } = params;
		const list = usagesOf(name, ['secret'], usages);
		const derivable = (name === 'PBKDF2' || name === 'HKDF');
		let raw;
		if (format === 'raw') {
			raw = data;
		} else if (format === 'jwk' && !derivable) {
			checkJwk(jwk, 'oct', list, extractable, (name === 'HMAC') ? 'sig' : 'enc');
			raw = fromBase64Url(jwk.k, 'k');
		} else {
			throw fail('NotSupportedError', `${name} keys can't be imported as ${format}`);
		}
		let algorithm;
		if (name === 'HMAC') {
			const hash = hashOf(params.hash);
			if (raw.length === 0) {
				throw fail('DataError', 'the HMAC key is empty');
			}
			let length = raw.length * 8;
			if (params.length !== undefined) {
				if (!Number.isInteger(params.length) || params.length > length || params.length <= length - 8) {
					throw fail('DataError', "the length doesn't match the key data");
				}
				length = params.length;
			}
			algorithm = { name, hash: { name: hash }, length };
		} else if (derivable) {
			if (extractable) {
				throw fail('SyntaxError', `${name} keys can't be extractable`);
			}
			algorithm = { name };
		} else {
			if (![16, 24, 32].includes(raw.length)) {
				throw fail('DataError', 'an AES key has 16, 24 or 32 bytes');
			}
			algorithm = { name, length: raw.length * 8 };
		}
		if (jwk?.alg !== undefined && jwk.alg !== secretAlg(algorithm, raw.length)) {
			throw fail('DataError', `the jwk alg ${jwk.alg} doesn't match ${name}`);
		}
		needUsages(list);
		const handle = await natives.cryptoImport('raw', 'secret', raw, '');
		return makeKey(handle, 'secret', extractable, algorithm, list);
	};

	const importPair = async (format, data, jwk, params, extractable, usages) => {
		const { name } = params;
		const kind = KIND[name];
		const algorithm = { name };
		let curve = '';
		let hash = '';
		if (kind === 'EC') {
			curve = params.namedCurve;
			if (!CURVES.includes(curve)) {
				throw fail('NotSupportedError', 'the namedCurve is P-256, P-384 or P-521');
			}
			algorithm.namedCurve = curve;
		} else if (kind === 'RSA') {
			hash = hashOf(params.hash);
		}
		let handle;
		let type;
		let list;
		if (format === 'jwk') {
			const isPrivate = (jwk.d !== undefined);
			type = isPrivate ? 'private' : 'public';
			list = usagesOf(name, [type], usages);
			checkJwk(jwk, KTY[kind], list, extractable, SIGNERS.includes(name) ? 'sig' : 'enc');
			if (kind === 'EC' && jwk.crv !== curve) {
				throw fail('DataError', "the jwk crv doesn't match namedCurve");
			} else if ((kind === 'Ed25519' || kind === 'X25519') && jwk.crv !== name) {
				throw fail('DataError', `the jwk crv must be ${name}`);
			} else if (jwk.alg !== undefined) {
				const expected = (name === 'ECDSA')
					? [ES_ALG[curve]]
					: (name === 'Ed25519')
					? ['Ed25519', 'EdDSA']
					: (kind === 'RSA')
					? [rsaAlg(name, hash)]
					: [jwk.alg];
				if (!expected.includes(jwk.alg)) {
					throw fail('DataError', `the jwk alg ${jwk.alg} doesn't match ${name}`);
				}
			}
			const fields = JWK_FIELDS[kind][isPrivate ? 1 : 0];
			const parts = fields.map((field) => fromBase64Url(jwk[field], field));
			handle = await natives.cryptoImportJwk(kind, curve, parts);
		} else {
			if (format === 'raw' && kind === 'RSA') {
				throw fail('NotSupportedError', "RSA keys can't be imported as raw");
			}
			type = (format === 'pkcs8') ? 'private' : 'public';
			list = usagesOf(name, [type], usages);
			handle = await natives.cryptoImport(format, kind, data, curve);
		}
		if (type === 'private') {
			needUsages(list);
		}
		if (kind === 'RSA') {
			const info = natives.cryptoInfo(handle);
			algorithm.modulusLength = info.bits;
			algorithm.publicExponent = info.exponent;
			algorithm.hash = { name: hash };
		}
		return makeKey(handle, type, extractable, algorithm, list);
	};

	const importAs = (format, keyData, params, extractable, usages) => {
		if (!FORMATS.includes(format)) {
			throw new TypeError(`the key format is ${FORMATS.join(', ')}`);
		}
		let data = null;
		let jwk = null;
		if (format === 'jwk') {
			if (keyData === null
				|| typeof keyData !== 'object'
				|| ArrayBuffer.isView(keyData)
				|| keyData instanceof ArrayBuffer) {
				throw new TypeError('a jwk is a plain object');
			}
			jwk = keyData;
		} else {
			data = bytesOf(keyData, 'keyData');
		}
		return (KIND[params.name] === 'secret')
			? importSecret(format, data, jwk, params, extractable, usages)
			: importPair(format, data, jwk, params, extractable, usages);
	};

	const exportAs = async (format, slot) => {
		if (!FORMATS.includes(format)) {
			throw new TypeError(`the key format is ${FORMATS.join(', ')}`);
		}
		const { algorithm } = slot;
		const kind = KIND[algorithm.name];
		if (format !== 'jwk') {
			return natives.cryptoExport(format, slot.handle);
		}
		const parts = await natives.cryptoExportJwk(slot.handle);
		const jwk = { kty: KTY[kind] };
		if (kind === 'secret') {
			jwk.k = toBase64Url(parts[0]);
			jwk.alg = secretAlg(algorithm, parts[0].length);
		} else {
			if (kind === 'EC') {
				jwk.crv = algorithm.namedCurve;
			} else if (kind !== 'RSA') {
				jwk.crv = algorithm.name;
			}
			const fields = JWK_FIELDS[kind][(slot.type === 'private') ? 1 : 0];
			fields.forEach((field, index) => {
				jwk[field] = toBase64Url(parts[index]);
			});
			if (kind === 'RSA') {
				jwk.alg = rsaAlg(algorithm.name, algorithm.hash.name);
			} else if (algorithm.name === 'Ed25519') {
				jwk.alg = 'Ed25519';
			}
		}
		jwk.key_ops = [...slot.usages];
		jwk.ext = slot.extractable;
		return jwk;
	};

	const cipher = (encrypt, params, slot, data) => {
		const run = encrypt ? natives.cryptoEncrypt : natives.cryptoDecrypt;
		switch (params.name) {
		case 'AES-GCM': {
			const iv = bytesOf(params.iv, 'iv');
			const tagLength = params.tagLength ?? 128;
			const additional = (params.additionalData === undefined)
				? undefined
				: bytesOf(params.additionalData, 'additionalData');
			if (!TAG_LENGTHS.includes(tagLength)) {
				throw fail('OperationError', `tagLength is ${TAG_LENGTHS.join(', ')}`);
			} else if (iv.length === 0) {
				throw fail('OperationError', 'the iv is empty');
			}
			return run('AES-GCM', slot.handle, data, iv, additional, tagLength);
		}
		case 'AES-CBC': {
			const iv = bytesOf(params.iv, 'iv');
			if (iv.length !== 16) {
				throw fail('OperationError', 'the AES-CBC iv has 16 bytes');
			}
			return run('AES-CBC', slot.handle, data, iv);
		}
		case 'AES-CTR': {
			const counter = bytesOf(params.counter, 'counter');
			const { length } = params;
			if (counter.length !== 16) {
				throw fail('OperationError', 'the AES-CTR counter has 16 bytes');
			} else if (!Number.isInteger(length) || length < 1 || length > 128) {
				throw fail('OperationError', 'the AES-CTR length is from 1 to 128');
			}
			return run('AES-CTR', slot.handle, data, counter, length);
		}
		case 'AES-KW':
			return run('AES-KW', slot.handle, data);
		case 'RSA-OAEP': {
			const label = (params.label === undefined) ? undefined : bytesOf(params.label, 'label');
			return run('RSA-OAEP', slot.handle, data, slot.algorithm.hash.name, label);
		}
		}
		throw fail('NotSupportedError', `${params.name} doesn't encrypt`);
	};

	const signParams = (params, slot) => {
		switch (params.name) {
		case 'ECDSA':
			return [hashOf(params.hash), 0];
		case 'RSA-PSS': {
			const { saltLength } = params;
			if (!Number.isInteger(saltLength) || saltLength < 0) {
				throw new TypeError('saltLength must be a non-negative integer');
			}
			return [slot.algorithm.hash.name, saltLength];
		}
		case 'Ed25519':
			return ['', 0];
		}
		return [slot.algorithm.hash.name, 0];
	};

	const derive = (params, slot, length) => {
		const bits = (length === null || length === undefined) ? null : length;
		if (bits !== null && (!Number.isInteger(bits) || bits < 0)) {
			throw new TypeError('length must be a non-negative integer or null');
		}
		switch (params.name) {
		case 'PBKDF2': {
			const hash = hashOf(params.hash);
			const salt = bytesOf(params.salt, 'salt');
			const { iterations } = params;
			if (bits === null || bits === 0 || bits % 8) {
				throw fail('OperationError', 'PBKDF2 derives a non-zero multiple of 8 bits');
			} else if (!Number.isInteger(iterations) || iterations < 1) {
				throw fail('OperationError', 'iterations must be at least 1');
			}
			return natives.cryptoDerive('PBKDF2', slot.handle, bits, hash, salt, iterations);
		}
		case 'HKDF': {
			const hash = hashOf(params.hash);
			const salt = bytesOf(params.salt, 'salt');
			const info = bytesOf(params.info, 'info');
			if (bits === null || bits % 8) {
				throw fail('OperationError', 'HKDF derives a multiple of 8 bits');
			} else if (bits === 0) {
				return Promise.resolve(new ArrayBuffer(0));
			}
			return natives.cryptoDerive('HKDF', slot.handle, bits, hash, salt, info);
		}
		case 'ECDH':
		case 'X25519': {
			const other = slots.get(params.public);
			if (!other) {
				throw new TypeError('public must be a CryptoKey');
			} else if (other.type !== 'public') {
				throw fail('InvalidAccessError', 'public must be a public key');
			} else if (other.algorithm.name !== params.name) {
				throw fail('InvalidAccessError', `public must be a ${params.name} key`);
			} else if (params.name === 'ECDH' && other.algorithm.namedCurve !== slot.algorithm.namedCurve) {
				throw fail('InvalidAccessError', 'both keys must be on the same curve');
			}
			return natives.cryptoDerive(params.name, slot.handle, bits ?? -1, other.handle);
		}
		}
		throw fail('NotSupportedError', `${params.name} doesn't derive`);
	};

	const derivedLength = (target) => {
		if (KIND[target.name] !== 'secret') {
			throw fail('NotSupportedError', `${target.name} keys can't be derived`);
		} else if (target.name === 'HMAC') {
			const hash = hashOf(target.hash);
			if (target.length === undefined) {
				return BLOCK_BITS[hash];
			} else if (!Number.isInteger(target.length) || target.length <= 0) {
				throw new TypeError('the HMAC length must be a positive integer');
			}
			return target.length;
		} else if (target.name === 'PBKDF2' || target.name === 'HKDF') {
			return null;
		} else if (![128, 192, 256].includes(target.length)) {
			throw fail('OperationError', 'the AES length is 128, 192 or 256');
		}
		return target.length;
	};

	const exponentValue = (bytes) => bytes.reduce((value, byte) => value * 256 + byte, 0);

	class SubtleCrypto {
		constructor(given) {
			if (given !== token) {
				throw new TypeError('Illegal constructor');
			}
		}

		async digest(algorithm, data) {
			const hash = hashOf(algorithm);
			return natives.cryptoDigest(hash, bytesOf(data, 'data'));
		}

		async encrypt(algorithm, key, data) {
			const params = normalize('encrypt', algorithm);
			const bytes = bytesOf(data, 'data');
			const slot = useKey(key, params.name, 'encrypt', 'encrypt');
			return cipher(true, params, slot, bytes);
		}

		async decrypt(algorithm, key, data) {
			const params = normalize('encrypt', algorithm);
			const bytes = bytesOf(data, 'data');
			const slot = useKey(key, params.name, 'decrypt', 'decrypt');
			return cipher(false, params, slot, bytes);
		}

		async sign(algorithm, key, data) {
			const params = normalize('sign', algorithm);
			const bytes = bytesOf(data, 'data');
			const slot = useKey(key, params.name, 'sign', 'sign');
			const [hash, salt] = signParams(params, slot);
			return natives.cryptoSign(params.name, slot.handle, bytes, hash, salt);
		}

		async verify(algorithm, key, signature, data) {
			const params = normalize('sign', algorithm);
			const given = bytesOf(signature, 'signature');
			const bytes = bytesOf(data, 'data');
			const slot = useKey(key, params.name, 'verify', 'verify');
			const [hash, salt] = signParams(params, slot);
			return natives.cryptoVerify(params.name, slot.handle, given, bytes, hash, salt);
		}

		async generateKey(algorithm, extractable, usages) {
			const params = normalize('generateKey', algorithm);
			const { name } = params;
			const kind = KIND[name];
			if (kind === 'secret') {
				const list = usagesOf(name, ['secret'], usages);
				let generated;
				let size;
				if (name === 'HMAC') {
					const hash = hashOf(params.hash);
					const length = params.length ?? BLOCK_BITS[hash];
					if (!Number.isInteger(length) || length <= 0 || length % 8) {
						throw fail('OperationError', 'the HMAC length is a positive multiple of 8');
					}
					generated = { name, hash: { name: hash }, length };
					size = length / 8;
				} else {
					if (![128, 192, 256].includes(params.length)) {
						throw fail('OperationError', 'the AES length is 128, 192 or 256');
					}
					generated = { name, length: params.length };
					size = params.length / 8;
				}
				needUsages(list);
				const handle = await natives.cryptoGenerate('secret', size);
				return makeKey(handle, 'secret', extractable, generated, list);
			}
			const list = usagesOf(name, ['public', 'private'], usages);
			const privateUsages = list.filter((usage) => ALLOWED[name].private.includes(usage));
			const publicUsages = list.filter((usage) => ALLOWED[name].public.includes(usage));
			const generated = { name };
			let pair;
			if (kind === 'EC') {
				if (!CURVES.includes(params.namedCurve)) {
					throw fail('NotSupportedError', 'the namedCurve is P-256, P-384 or P-521');
				}
				generated.namedCurve = params.namedCurve;
				needUsages(privateUsages);
				pair = await natives.cryptoGenerate('EC', params.namedCurve);
			} else if (kind === 'RSA') {
				const hash = hashOf(params.hash);
				const { modulusLength } = params;
				const exponent = bytesOf(params.publicExponent, 'publicExponent').slice();
				if (!Number.isInteger(modulusLength) || modulusLength < 1024 || modulusLength > 16384 || modulusLength % 8) {
					throw fail('OperationError', 'modulusLength is a multiple of 8 from 1024 to 16384');
				} else if (![3, 65537].includes(exponentValue(exponent))) {
					throw fail('OperationError', 'publicExponent is 3 or 65537');
				}
				Object.assign(generated, { modulusLength, publicExponent: exponent, hash: { name: hash } });
				needUsages(privateUsages);
				pair = await natives.cryptoGenerate('RSA', modulusLength, exponent);
			} else {
				needUsages(privateUsages);
				pair = await natives.cryptoGenerate(kind);
			}
			return {
				publicKey: makeKey(pair[0], 'public', true, copyAlgorithm(generated), publicUsages),
				privateKey: makeKey(pair[1], 'private', extractable, generated, privateUsages),
			};
		}

		async deriveKey(algorithm, baseKey, derivedKeyType, extractable, usages) {
			const params = normalize('deriveBits', algorithm);
			const target = normalize('importKey', derivedKeyType);
			const length = derivedLength(target);
			const slot = useKey(baseKey, params.name, 'deriveKey', 'deriveKey');
			const bits = await derive(params, slot, length);
			return importAs('raw', bits, target, extractable, usages);
		}

		async deriveBits(algorithm, baseKey, length = null) {
			const params = normalize('deriveBits', algorithm);
			const slot = useKey(baseKey, params.name, 'deriveBits', 'deriveBits');
			return derive(params, slot, length);
		}

		async importKey(format, keyData, algorithm, extractable, usages) {
			const params = normalize('importKey', algorithm);
			return importAs(String(format), keyData, params, extractable, usages);
		}

		async exportKey(format, key) {
			const slot = slotOf(key, 'exportKey');
			if (!slot.extractable) {
				throw fail('InvalidAccessError', 'the key is not extractable');
			}
			return exportAs(String(format), slot);
		}

		async wrapKey(format, key, wrappingKey, wrapAlgorithm) {
			const params = normalize('wrapKey', wrapAlgorithm);
			const wrapping = useKey(wrappingKey, params.name, 'wrapKey', 'wrapKey');
			const slot = slotOf(key, 'wrapKey');
			if (!slot.extractable) {
				throw fail('InvalidAccessError', 'the key is not extractable');
			}
			const exported = await exportAs(String(format), slot);
			const bytes = (format === 'jwk')
				? new TextEncoder().encode(JSON.stringify(exported))
				: new Uint8Array(exported);
			return cipher(true, params, wrapping, bytes);
		}

		async unwrapKey(format, wrappedKey, unwrappingKey, unwrapAlgorithm, unwrappedKeyAlgorithm, extractable, usages) {
			const params = normalize('wrapKey', unwrapAlgorithm);
			const target = normalize('importKey', unwrappedKeyAlgorithm);
			const given = bytesOf(wrappedKey, 'wrappedKey');
			const slot = useKey(unwrappingKey, params.name, 'unwrapKey', 'unwrapKey');
			const bytes = new Uint8Array(await cipher(false, params, slot, given));
			if (String(format) !== 'jwk') {
				return importAs(String(format), bytes, target, extractable, usages);
			}
			let jwk;
			try {
				jwk = JSON.parse(new TextDecoder().decode(bytes));
			} catch {
				throw fail('DataError', 'the unwrapped data is not a jwk');
			}
			return importAs('jwk', jwk, target, extractable, usages);
		}
	}
	Object.defineProperty(SubtleCrypto.prototype, Symbol.toStringTag, {
		value: 'SubtleCrypto',
		configurable: true,
	});

	Object.defineProperty(globalThis, 'CryptoKey', {
		value: CryptoKey,
		writable: true,
		configurable: true,
	});
	Object.defineProperty(globalThis, 'SubtleCrypto', {
		value: SubtleCrypto,
		writable: true,
		configurable: true,
	});

	globalThis.__teleExtensions.push({
		name: 'crypto',
		globals(given) {
			natives = given;
			Object.defineProperty(globalThis.crypto, 'subtle', {
				value: Object.freeze(new SubtleCrypto(token)),
				enumerable: true,
				configurable: true,
			});
		},
	});
})();
