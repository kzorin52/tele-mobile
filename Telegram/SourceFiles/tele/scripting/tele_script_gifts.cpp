#include "tele/scripting/tele_script_gifts.h"

#include "tele/scripting/tele_script_native.h"
#include "tele/scripting/tele_script_tl.h"

#include <string>

namespace Tele::Scripting {
namespace {

enum class Op {
	Read,
	Write,
};

constexpr auto kFormInvoiceOffset = std::size_t(8);
constexpr auto kSendInvoiceOffset = std::size_t(12);

JSValue NativeGifts(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto what = (argc > 0 && JS_IsString(argv[0]))
		? ToStd(ctx, argv[0])
		: std::string("tg.gifts");
	const auto capability = (Op(magic) == Op::Write)
		? Capability::AccountWrite
		: Capability::AccountRead;
	return Permitted(ctx, capability, "gifts", what.c_str())
		? JS_UNDEFINED
		: JS_EXCEPTION;
}

constexpr auto kTypings = std::string_view(R"TS(
declare module 'tele' {
  export interface Tg {
    readonly gifts: Gifts
    readonly stars: Stars
  }

  export type GiftRarity = number | 'uncommon' | 'rare' | 'epic' | 'legendary'

  export interface GiftModel {
    name: string
    rarity: GiftRarity | null
    document: tl.TypeDocument
    crafted: boolean
  }

  export interface GiftPattern {
    name: string
    rarity: GiftRarity | null
    document: tl.TypeDocument
  }

  export interface GiftBackdrop {
    name: string
    rarity: GiftRarity | null
    centerColor: number
    edgeColor: number
    patternColor: number
    textColor: number
  }

  export interface GiftOriginalDetails {
    sender: bigint | null
    recipient: bigint | null
    date: number
    message: TextWithEntities | null
  }

  export interface GiftValue {
    amount: bigint
    currency: string
    usd: bigint | null
  }

  export interface GiftAvailability {
    total: number
    remains: number | null
    issued: number | null
  }

  export interface Gift {
    unique: boolean
    id: bigint
    giftId: bigint
    slug: string | null
    link: string | null
    title: string | null
    number: number | null
    owner: bigint | null
    ownerName: string | null
    model: GiftModel | null
    pattern: GiftPattern | null
    backdrop: GiftBackdrop | null
    originalDetails: GiftOriginalDetails | null
    attributes: tl.TypeStarGiftAttribute[]
    sticker: tl.TypeDocument | null
    stars: bigint | null
    convertStars: bigint | null
    upgradeStars: bigint | null
    resaleStars: bigint | null
    limited: boolean
    soldOut: boolean
    availability: GiftAvailability | null
    value: GiftValue | null
    raw: tl.TypeStarGift
  }

  export interface SavedGift extends Gift {
    input: tl.TypeInputSavedStarGift | null
    from: bigint | null
    fromName: string | null
    date: number
    message: TextWithEntities | null
    visible: boolean
    pinned: boolean
    nameHidden: boolean
    canUpgrade: boolean
    upgradePrepaid: boolean
    canConvert: boolean
    canTransfer: boolean
    transferStars: bigint | null
    canTransferAt: number | null
    canResellAt: number | null
    saved: tl.RawSavedStarGift
  }

  export type GiftLike = SavedGift | Gift | string | tl.TypeInputSavedStarGift

  export interface GiftListOptions {
    limit?: number
    offset?: string
  }

  export interface SavedGiftsPage {
    gifts: SavedGift[]
    count: number
    nextOffset: string | null
  }

  export interface GiftValueInfo {
    currency: string
    value: bigint
    isAverage: boolean
    lastSaleOnFragment: boolean
    initialSaleDate: number
    initialSaleStars: bigint
    initialSalePrice: bigint
    lastSaleDate: number | null
    lastSalePrice: bigint | null
    floorPrice: bigint | null
    raw: tl.payments.RawUniqueStarGiftValueInfo
  }

  export interface GiftActionResult {
    stars: bigint
    gift: Gift | null
    updates: tl.TypeUpdates | null
  }

  export interface Gifts {
    list(peer?: InputPeerLike | null, options?: GiftListOptions): Promise<SavedGiftsPage>
    get(slug: string): Promise<Gift>
    catalog(): Promise<Gift[]>
    value(slug: string): Promise<GiftValueInfo>
    transfer(gift: GiftLike, to: InputPeerLike): Promise<GiftActionResult>
    convert(gift: GiftLike): Promise<void>
    upgrade(gift: GiftLike, options?: { keepDetails?: boolean }): Promise<GiftActionResult>
    sell(gift: GiftLike, options: { price: bigint | number }): Promise<void>
    unlist(gift: GiftLike): Promise<void>
    setPinned(gifts: GiftLike[], peer?: InputPeerLike): Promise<void>
    setVisible(gift: GiftLike, visible: boolean): Promise<void>
  }

  export interface StarsBalance {
    stars: bigint
    nanos: number
    raw: tl.payments.RawStarsStatus
  }

  export type StarsSource =
    | 'peer'
    | 'appStore'
    | 'playMarket'
    | 'premiumBot'
    | 'fragment'
    | 'ads'
    | 'api'
    | 'unsupported'

  export interface StarsTransaction {
    id: string
    stars: bigint
    nanos: number
    date: number
    source: StarsSource
    peer: bigint | null
    peerName: string | null
    title: string | null
    description: string | null
    refund: boolean
    pending: boolean
    failed: boolean
    gift: Gift | null
    raw: tl.RawStarsTransaction
  }

  export interface StarsHistoryPage {
    transactions: StarsTransaction[]
    nextOffset: string | null
  }

  export interface Stars {
    balance(): Promise<StarsBalance>
    history(options?: { limit?: number, offset?: string }): Promise<StarsHistoryPage>
  }
}
)TS");

} // namespace

void AddGiftsNatives(JSContext *ctx, JSValueConst natives) {
	AddNatives(ctx, natives, {
		{ "giftsRead", NativeGifts, 1, int(Op::Read) },
		{ "giftsWrite", NativeGifts, 1, int(Op::Write) },
	});
}

std::string_view GiftsTypings() {
	return kTypings;
}

std::vector<Grant> GiftPaymentGrants(
		std::string_view method,
		std::string_view bytes) {
	const auto offset = (method == "payments.getPaymentForm")
		? kFormInvoiceOffset
		: (method == "payments.sendStarsForm")
		? kSendInvoiceOffset
		: std::size_t();
	if (!offset || bytes.size() <= offset) {
		return {};
	}
	switch (LeadingId(bytes.substr(offset))) {
	case mtpc_inputInvoiceStarGiftUpgrade:
	case mtpc_inputInvoiceStarGiftTransfer:
		return { Grant{
			.capability = Capability::AccountWrite,
			.scope = "gifts",
		} };
	}
	return {};
}

} // namespace Tele::Scripting
