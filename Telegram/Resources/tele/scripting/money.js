(() => {
	const NANO = 1000000000n;

	const gramsOf = (nano) => {
		const negative = (nano < 0n);
		const value = negative ? -nano : nano;
		const fraction = (value % NANO).toString().padStart(9, '0').replace(/0+$/, '');
		return `${negative ? '-' : ''}${value / NANO}${fraction ? `.${fraction}` : ''}`;
	};

	globalThis.__teleExtensions.push({
		name: 'money',
		tg(tg, natives) {
			const money = {
				async balance() {
					const balance = await natives.moneyBalance();
					return balance ? Object.freeze({ ...balance, grams: gramsOf(balance.nano) }) : null;
				},
				onIncoming(callback) {
					if (typeof callback !== 'function') {
						throw new TypeError('tg.money.onIncoming(function)');
					}
					const id = natives.moneyWatch((transfer) => callback(Object.freeze({ ...transfer, grams: gramsOf(transfer.nano) })));
					return __teleDisposer(() => natives.moneyUnwatch(id));
				},
			};
			Object.defineProperty(tg, 'money', { value: Object.freeze(money), enumerable: true });
		},
	});
})();
