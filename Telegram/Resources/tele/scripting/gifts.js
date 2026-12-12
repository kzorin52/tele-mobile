(() => {
	const CHANNEL_SHIFT = 1000000000000n;
	const DEFAULT_LIMIT = 50;
	const MAX_LIMIT = 100;
	const SLUG_LINK = /^(?:https?:\/\/)?(?:www\.)?(?:t\.me|telegram\.me)\/nft\//i;
	const SOURCES = {
		starsTransactionPeer: 'peer',
		starsTransactionPeerAppStore: 'appStore',
		starsTransactionPeerPlayMarket: 'playMarket',
		starsTransactionPeerPremiumBot: 'premiumBot',
		starsTransactionPeerFragment: 'fragment',
		starsTransactionPeerAds: 'ads',
		starsTransactionPeerAPI: 'api',
	};
	const RARITY = 'starGiftAttributeRarity';

	const markedId = (peer) => {
		switch (peer?._) {
		case 'peerUser':
			return peer.userId;
		case 'peerChat':
			return -peer.chatId;
		case 'peerChannel':
			return -CHANNEL_SHIFT - peer.channelId;
		}
		return null;
	};

	const namesOf = (result) => {
		const names = new Map();
		for (const user of result?.users ?? []) {
			if (user._ === 'user') {
				names.set(user.id, [user.firstName, user.lastName].filter(Boolean).join(' '));
			}
		}
		for (const chat of result?.chats ?? []) {
			if (chat._ === 'chat' || chat._ === 'chatForbidden') {
				names.set(-chat.id, chat.title);
			} else if (chat._ === 'channel' || chat._ === 'channelForbidden') {
				names.set(-CHANNEL_SHIFT - chat.id, chat.title);
			}
		}
		return names;
	};

	const textOf = (text) => (text ? { text: text.text, entities: text.entities ?? [] } : null);

	const rarityOf = (rarity) => {
		if (rarity?._ === RARITY) {
			return rarity.permille;
		}
		const level = rarity?._?.startsWith(RARITY) ? rarity._.slice(RARITY.length) : '';
		return level ? level.toLowerCase() : null;
	};

	const slugOf = (value, what) => {
		const slug = (typeof value === 'string')
			? value.trim().replace(SLUG_LINK, '').replace(/[/?#].*$/, '')
			: '';
		if (!slug) {
			throw new TypeError(`${what} needs a unique gift slug or a t.me/nft/ link`);
		}
		return slug;
	};

	const limitOf = (value, what) => {
		if (value === undefined || value === null) {
			return DEFAULT_LIMIT;
		} else if (!Number.isInteger(value) || value < 1 || value > MAX_LIMIT) {
			throw new TypeError(`${what}: limit is a whole number from 1 to ${MAX_LIMIT}`);
		}
		return value;
	};

	const offsetOf = (value, what) => {
		if (value === undefined || value === null) {
			return '';
		} else if (typeof value !== 'string') {
			throw new TypeError(`${what}: offset is the nextOffset string of the previous page`);
		}
		return value;
	};

	const giftOf = (raw, names) => {
		if (raw._ === 'starGiftUnique') {
			const find = (type) => raw.attributes.find((attribute) => attribute._ === type);
			const model = find('starGiftAttributeModel');
			const pattern = find('starGiftAttributePattern');
			const backdrop = find('starGiftAttributeBackdrop');
			const details = find('starGiftAttributeOriginalDetails');
			const owner = markedId(raw.ownerId);
			return {
				unique: true,
				id: raw.id,
				giftId: raw.giftId,
				slug: raw.slug,
				link: `https://t.me/nft/${raw.slug}`,
				title: raw.title,
				number: raw.num,
				owner,
				ownerName: raw.ownerName ?? ((owner === null) ? null : (names.get(owner) ?? null)),
				model: model
					? {
						name: model.name,
						rarity: rarityOf(model.rarity),
						document: model.document,
						crafted: model.crafted === true,
					}
					: null,
				pattern: pattern
					? { name: pattern.name, rarity: rarityOf(pattern.rarity), document: pattern.document }
					: null,
				backdrop: backdrop
					? {
						name: backdrop.name,
						rarity: rarityOf(backdrop.rarity),
						centerColor: backdrop.centerColor,
						edgeColor: backdrop.edgeColor,
						patternColor: backdrop.patternColor,
						textColor: backdrop.textColor,
					}
					: null,
				originalDetails: details
					? {
						sender: markedId(details.senderId),
						recipient: markedId(details.recipientId),
						date: details.date,
						message: textOf(details.message),
					}
					: null,
				attributes: raw.attributes,
				sticker: model?.document ?? null,
				stars: null,
				convertStars: null,
				upgradeStars: null,
				resaleStars: raw.resellAmount?.find((amount) => amount._ === 'starsAmount')?.amount ?? null,
				limited: true,
				soldOut: false,
				availability: { total: raw.availabilityTotal, remains: null, issued: raw.availabilityIssued },
				value: (raw.valueAmount === undefined)
					? null
					: { amount: raw.valueAmount, currency: raw.valueCurrency ?? '', usd: raw.valueUsdAmount ?? null },
				raw,
			};
		}
		return {
			unique: false,
			id: raw.id,
			giftId: raw.id,
			slug: null,
			link: null,
			title: raw.title ?? null,
			number: null,
			owner: null,
			ownerName: null,
			model: null,
			pattern: null,
			backdrop: null,
			originalDetails: null,
			attributes: [],
			sticker: raw.sticker ?? null,
			stars: raw.stars,
			convertStars: raw.convertStars,
			upgradeStars: raw.upgradeStars ?? null,
			resaleStars: null,
			limited: raw.limited === true,
			soldOut: raw.soldOut === true,
			availability: raw.limited
				? { total: raw.availabilityTotal ?? 0, remains: raw.availabilityRemains ?? null, issued: null }
				: null,
			value: null,
			raw,
		};
	};

	const savedOf = (saved, peer, names, now) => {
		const gift = giftOf(saved.gift, names);
		const self = (peer._ === 'inputPeerSelf');
		const chat = (peer._ === 'inputPeerChat' || peer._.startsWith('inputPeerChannel'));
		const input = (self && saved.msgId !== undefined)
			? { _: 'inputSavedStarGiftUser', msgId: saved.msgId }
			: (chat && saved.savedId !== undefined)
			? { _: 'inputSavedStarGiftChat', peer, savedId: saved.savedId }
			: ((self || chat) && gift.slug)
			? { _: 'inputSavedStarGiftSlug', slug: gift.slug }
			: null;
		const from = markedId(saved.fromId);
		const convertStars = saved.convertStars ?? gift.convertStars;
		return {
			...gift,
			convertStars,
			input,
			from,
			fromName: (from === null) ? null : (names.get(from) ?? null),
			date: saved.date,
			message: textOf(saved.message),
			visible: saved.unsaved !== true,
			pinned: saved.pinnedToTop === true,
			nameHidden: saved.nameHidden === true,
			canUpgrade: input !== null && saved.canUpgrade === true,
			upgradePrepaid: saved.upgradeStars !== undefined,
			canConvert: input !== null
				&& !gift.unique
				&& saved.refunded !== true
				&& (convertStars ?? 0n) > 0n,
			canTransfer: input !== null && gift.unique && !((saved.canTransferAt ?? 0) > now),
			transferStars: saved.transferStars ?? null,
			canTransferAt: saved.canTransferAt ?? null,
			canResellAt: saved.canResellAt ?? null,
			saved,
		};
	};

	const savedOrNull = (gift) => ((gift !== null && typeof gift === 'object' && gift.saved?._ === 'savedStarGift') ? gift : null);

	const inputOf = (gift, what) => {
		if (typeof gift === 'string') {
			return { _: 'inputSavedStarGiftSlug', slug: slugOf(gift, what) };
		} else if (gift !== null && typeof gift === 'object') {
			if (gift.input?._) {
				return gift.input;
			}
			switch (gift._) {
			case 'inputSavedStarGiftUser':
			case 'inputSavedStarGiftChat':
			case 'inputSavedStarGiftSlug':
				return gift;
			}
			if (typeof gift.slug === 'string' && gift.slug) {
				return { _: 'inputSavedStarGiftSlug', slug: gift.slug };
			}
		}
		throw new TypeError(`${what} needs one of your gifts: a SavedGift from tg.gifts.list, a unique gift (or its slug) or a TL input saved star gift`);
	};

	const updatesOf = (updates) => (updates?.updates ?? (updates?.update ? [updates.update] : []));

	const uniqueIn = (updates) => {
		for (const update of updatesOf(updates)) {
			const action = update?.message?.action;
			if (action?._ === 'messageActionStarGiftUnique') {
				return giftOf(action.gift, namesOf(updates));
			}
		}
		return null;
	};

	const starsOf = (amount) => ({ stars: amount?.amount ?? 0n, nanos: amount?.nanos ?? 0 });

	globalThis.__teleExtensions.push({
		name: 'gifts',
		tg(tg, natives, { resolvePeer }) {
			const read = (what) => natives.giftsRead(what);
			const write = (what) => natives.giftsWrite(what);

			const pay = async (invoice, free, what) => {
				let form = null;
				try {
					form = await tg.call({ _: 'payments.getPaymentForm', invoice });
				} catch (error) {
					if (error instanceof RpcError && error.type === 'NO_PAYMENT_NEEDED') {
						return { stars: 0n, updates: await free() };
					}
					throw error;
				}
				if (form._ !== 'payments.paymentFormStarGift' && form._ !== 'payments.paymentFormStars') {
					throw new TeleError('unsupported', `${what}: the server asked for a payment form tele can't pay (${form._})`);
				}
				const price = form.invoice.prices[0]?.amount;
				if (form.invoice.currency !== 'XTR' || price === undefined) {
					throw new TeleError('unsupported', `${what}: this costs ${form.invoice.currency}, only stars are supported`);
				}
				const result = await tg.call({ _: 'payments.sendStarsForm', formId: form.formId, invoice });
				if (result._ !== 'payments.paymentResult') {
					throw new TeleError('unsupported', `${what}: the payment needs a confirmation in the browser`);
				}
				return { stars: price, updates: result.updates };
			};

			const done = (outcome) => ({
				stars: outcome.stars,
				gift: uniqueIn(outcome.updates),
				updates: outcome.updates ?? null,
			});

			const setPrice = async (gift, amount, what) => {
				const stargift = inputOf(gift, what);
				await tg.call({
					_: 'payments.updateStarGiftPrice',
					stargift,
					resellAmount: { _: 'starsAmount', amount, nanos: 0 },
				});
			};

			const gifts = Object.freeze({
				async list(peer, options = {}) {
					const what = 'tg.gifts.list';
					read(what);
					const limit = limitOf(options?.limit, what);
					const offset = offsetOf(options?.offset, what);
					const input = await resolvePeer((peer === undefined || peer === null) ? 'me' : peer);
					const result = await tg.call({ _: 'payments.getSavedStarGifts', peer: input, offset, limit });
					const names = namesOf(result);
					const now = Math.floor(Date.now() / 1000);
					return {
						gifts: result.gifts.map((saved) => savedOf(saved, input, names, now)),
						count: result.count,
						nextOffset: result.nextOffset || null,
					};
				},
				async get(slug) {
					const what = 'tg.gifts.get';
					read(what);
					const name = slugOf(slug, what);
					try {
						const result = await tg.call({ _: 'payments.getUniqueStarGift', slug: name });
						return giftOf(result.gift, namesOf(result));
					} catch (error) {
						if (error instanceof RpcError && error.type === 'STARGIFT_SLUG_INVALID') {
							throw new TeleError('not-found', `${what}: there's no unique gift ${name}`);
						}
						throw error;
					}
				},
				async catalog() {
					read('tg.gifts.catalog');
					const result = await tg.call({ _: 'payments.getStarGifts', hash: 0 });
					if (result._ !== 'payments.starGifts') {
						return [];
					}
					const names = namesOf(result);
					return result.gifts.map((raw) => giftOf(raw, names));
				},
				async value(slug) {
					const what = 'tg.gifts.value';
					read(what);
					const name = slugOf(slug, what);
					try {
						const raw = await tg.call({ _: 'payments.getUniqueStarGiftValueInfo', slug: name });
						return {
							currency: raw.currency,
							value: raw.value,
							isAverage: raw.valueIsAverage === true,
							lastSaleOnFragment: raw.lastSaleOnFragment === true,
							initialSaleDate: raw.initialSaleDate,
							initialSaleStars: raw.initialSaleStars,
							initialSalePrice: raw.initialSalePrice,
							lastSaleDate: raw.lastSaleDate ?? null,
							lastSalePrice: raw.lastSalePrice ?? null,
							floorPrice: raw.floorPrice ?? null,
							raw,
						};
					} catch (error) {
						if (error instanceof RpcError && error.type === 'STARGIFT_SLUG_INVALID') {
							throw new TeleError('not-found', `${what}: there's no unique gift ${name}`);
						}
						throw error;
					}
				},
				async transfer(gift, to) {
					const what = 'tg.gifts.transfer';
					write(what);
					const stargift = inputOf(gift, what);
					if (to === undefined || to === null) {
						throw new TypeError(`${what}(gift, to) needs the new owner`);
					}
					const toId = await resolvePeer(to);
					return done(await pay(
						{ _: 'inputInvoiceStarGiftTransfer', stargift, toId },
						() => tg.call({ _: 'payments.transferStarGift', stargift, toId }),
						what));
				},
				async convert(gift) {
					const what = 'tg.gifts.convert';
					write(what);
					await tg.call({ _: 'payments.convertStarGift', stargift: inputOf(gift, what) });
				},
				async upgrade(gift, options = {}) {
					const what = 'tg.gifts.upgrade';
					write(what);
					const stargift = inputOf(gift, what);
					const keep = (options?.keepDetails === true) ? { keepOriginalDetails: true } : {};
					const free = () => tg.call({ _: 'payments.upgradeStarGift', ...keep, stargift });
					if (savedOrNull(gift)?.upgradePrepaid) {
						return done({ stars: 0n, updates: await free() });
					}
					return done(await pay({ _: 'inputInvoiceStarGiftUpgrade', ...keep, stargift }, free, what));
				},
				async sell(gift, options) {
					const what = 'tg.gifts.sell';
					write(what);
					const price = options?.price;
					const amount = (typeof price === 'bigint')
						? price
						: Number.isSafeInteger(price)
						? BigInt(price)
						: 0n;
					if (amount <= 0n) {
						throw new TypeError(`${what}(gift, { price }) needs a price in whole stars above 0`);
					}
					await setPrice(gift, amount, what);
				},
				async unlist(gift) {
					write('tg.gifts.unlist');
					await setPrice(gift, 0n, 'tg.gifts.unlist');
				},
				async setPinned(list, peer) {
					const what = 'tg.gifts.setPinned';
					write(what);
					if (!Array.isArray(list)) {
						throw new TypeError(`${what}(gifts, peer?) needs an array of gifts ([] unpins all)`);
					}
					const stargift = list.map((gift) => inputOf(gift, what));
					const owner = (peer === undefined || peer === null)
						? (stargift.find((input) => input._ === 'inputSavedStarGiftChat')?.peer ?? { _: 'inputPeerSelf' })
						: await resolvePeer(peer);
					await tg.call({ _: 'payments.toggleStarGiftsPinnedToTop', peer: owner, stargift });
				},
				async setVisible(gift, visible) {
					const what = 'tg.gifts.setVisible';
					write(what);
					const stargift = inputOf(gift, what);
					await tg.call({ _: 'payments.saveStarGift', ...((visible === false) ? { unsave: true } : {}), stargift });
				},
			});

			const stars = Object.freeze({
				async balance() {
					read('tg.stars.balance');
					const raw = await tg.call({ _: 'payments.getStarsStatus', peer: { _: 'inputPeerSelf' } });
					return { ...starsOf(raw.balance), raw };
				},
				async history(options = {}) {
					const what = 'tg.stars.history';
					read(what);
					const limit = limitOf(options?.limit, what);
					const offset = offsetOf(options?.offset, what);
					const raw = await tg.call({
						_: 'payments.getStarsTransactions',
						peer: { _: 'inputPeerSelf' },
						offset,
						limit,
					});
					const names = namesOf(raw);
					return {
						transactions: (raw.history ?? []).map((transaction) => {
							const peer = (transaction.peer._ === 'starsTransactionPeer') ? markedId(transaction.peer.peer) : null;
							return {
								id: transaction.id,
								...starsOf(transaction.amount),
								date: transaction.date,
								source: SOURCES[transaction.peer._] ?? 'unsupported',
								peer,
								peerName: (peer === null) ? null : (names.get(peer) ?? null),
								title: transaction.title ?? null,
								description: transaction.description ?? null,
								refund: transaction.refund === true,
								pending: transaction.pending === true,
								failed: transaction.failed === true,
								gift: transaction.stargift ? giftOf(transaction.stargift, names) : null,
								raw: transaction,
							};
						}),
						nextOffset: raw.nextOffset || null,
					};
				},
			});

			Object.defineProperty(tg, 'gifts', { value: gifts, enumerable: true });
			Object.defineProperty(tg, 'stars', { value: stars, enumerable: true });
		},
	});
})();
