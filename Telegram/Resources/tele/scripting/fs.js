(() => {
	const checkPath = (method, value, name = 'path') => {
		if (typeof value !== 'string' || value === '') {
			throw new TypeError(`tg.fs.${method}: ${name} is a non-empty string`);
		}
		return value;
	};
	const option = (method, options, name) => {
		if (options === undefined || options === null) {
			return false;
		} else if (typeof options !== 'object') {
			throw new TypeError(`tg.fs.${method}: options is an object`);
		}
		return Boolean(options[name]);
	};
	const bytesOf = (value) => {
		if (value instanceof Uint8Array || value instanceof ArrayBuffer) {
			return value;
		} else if (ArrayBuffer.isView(value)) {
			return new Uint8Array(value.buffer, value.byteOffset, value.byteLength);
		}
		throw new TypeError('tg.fs.writeBytes: bytes are a Uint8Array, an ArrayBuffer or an ArrayBuffer view');
	};
	const signalOf = (method, options) => {
		if (options === undefined || options === null) {
			return undefined;
		} else if (typeof options !== 'object') {
			throw new TypeError(`tg.fs.${method}: options is an object`);
		}
		return options.signal;
	};
	globalThis.__teleExtensions.push({
		name: 'fs',
		tg(tg, natives) {
			const run = (method, options, start) => __teleAbortable(
				signalOf(method, options),
				`tg.fs.${method}`,
				start,
				natives.abort);
			const fs = {
				root: natives.fsRoot(),
				async readText(path, options) {
					checkPath('readText', path);
					return run('readText', options, (id) => natives.fsReadText(path, id));
				},
				async readBytes(path, options) {
					checkPath('readBytes', path);
					return run('readBytes', options, (id) => natives.fsReadBytes(path, id));
				},
				async writeText(path, text, options) {
					checkPath('writeText', path);
					if (typeof text !== 'string') {
						throw new TypeError('tg.fs.writeText: text is a string');
					}
					const append = option('writeText', options, 'append');
					return run('writeText', options, (id) => natives.fsWriteText(path, text, append, id));
				},
				async writeBytes(path, bytes, options) {
					checkPath('writeBytes', path);
					const data = bytesOf(bytes);
					const append = option('writeBytes', options, 'append');
					return run('writeBytes', options, (id) => natives.fsWriteBytes(path, data, append, id));
				},
				async list(path = '.', options = undefined) {
					checkPath('list', path);
					return run('list', options, (id) => natives.fsList(path, id));
				},
				async stat(path, options) {
					checkPath('stat', path);
					return run('stat', options, (id) => natives.fsStat(path, id));
				},
				async exists(path, options) {
					checkPath('exists', path);
					return run('exists', options, (id) => natives.fsExists(path, id));
				},
				async mkdir(path, options) {
					checkPath('mkdir', path);
					const recursive = option('mkdir', options, 'recursive');
					return run('mkdir', options, (id) => natives.fsMkdir(path, recursive, id));
				},
				async remove(path, options) {
					checkPath('remove', path);
					const recursive = option('remove', options, 'recursive');
					return run('remove', options, (id) => natives.fsRemove(path, recursive, id));
				},
				async rename(from, to, options) {
					checkPath('rename', from, 'from');
					checkPath('rename', to, 'to');
					return run('rename', options, (id) => natives.fsRename(from, to, id));
				},
				async copy(from, to, options) {
					checkPath('copy', from, 'from');
					checkPath('copy', to, 'to');
					return run('copy', options, (id) => natives.fsCopy(from, to, id));
				},
			};
			Object.defineProperty(tg, 'fs', { value: Object.freeze(fs), enumerable: true });
		},
	});
})();
