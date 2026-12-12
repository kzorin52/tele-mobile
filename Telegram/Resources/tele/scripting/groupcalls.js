(() => {
	globalThis.__teleExtensions.push({
		name: 'groupcalls',
		tg(tg, natives, { resolvePeer }) {
			const calls = tg.calls;
			const define = (name, value) => Object.defineProperty(calls, name, {
				value,
				enumerable: true,
				writable: true,
				configurable: true,
			});
			const setOneToOneMuted = calls.setMuted;
			const optionsOf = (options, what) => {
				if (options === undefined || options === null) {
					return {};
				} else if (typeof options !== 'object') {
					throw new TypeError(what);
				}
				return options;
			};
			define('group', () => natives.groupcallsCurrent());
			define('onGroupChange', (callback) => {
				if (typeof callback !== 'function') {
					throw new TypeError('tg.calls.onGroupChange(function)');
				}
				const id = natives.groupcallsOnChange((change) => callback(change.call, change.changes));
				return __teleDisposer(() => natives.groupcallsOff(id));
			});
			define('join', async (chat, options) => {
				const { muted, joinAs } = optionsOf(options, 'tg.calls.join(chat, { muted?, joinAs? })');
				const as = (joinAs === undefined || joinAs === null) ? null : await resolvePeer(joinAs);
				return natives.groupcallsJoin(await resolvePeer(chat), muted === undefined ? true : Boolean(muted), as);
			});
			define('leave', () => natives.groupcallsLeave());
			define('setMuted', (muted) => setOneToOneMuted(muted) || natives.groupcallsSetMuted(Boolean(muted)));
			define('raiseHand', (raised) => natives.groupcallsRaiseHand(Boolean(raised)));
			define('participants', async (chat, options) => {
				const { limit } = optionsOf(options, 'tg.calls.participants(chat?, { limit? })');
				if (limit !== undefined && (!Number.isInteger(limit) || limit < 1)) {
					throw new TypeError('tg.calls.participants: limit must be a positive integer');
				}
				const input = (chat === undefined || chat === null) ? null : await resolvePeer(chat);
				return natives.groupcallsParticipants(input, limit ?? 100);
			});
		},
	});
})();
