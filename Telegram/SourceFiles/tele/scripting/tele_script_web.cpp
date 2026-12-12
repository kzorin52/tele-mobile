#include "tele/scripting/tele_script_web.h"

#include "base/weak_ptr.h"
#include "tele/scripting/tele_script_instance.h"
#include "tele/scripting/tele_script_native.h"
#include "tele/scripting/tele_script_permissions.h"

#include <QtCore/QPointer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <memory>

namespace Tele::Scripting {
namespace {

constexpr auto kTypings = std::string_view(R"ts(
interface EventInit {
  bubbles?: boolean
  cancelable?: boolean
  composed?: boolean
}

declare class Event {
  constructor(type: string, eventInitDict?: EventInit)
  readonly type: string
  readonly target: EventTarget | null
  readonly srcElement: EventTarget | null
  readonly currentTarget: EventTarget | null
  readonly eventPhase: number
  readonly bubbles: boolean
  readonly cancelable: boolean
  readonly composed: boolean
  readonly defaultPrevented: boolean
  readonly isTrusted: boolean
  readonly timeStamp: number
  returnValue: boolean
  cancelBubble: boolean
  composedPath(): EventTarget[]
  preventDefault(): void
  stopPropagation(): void
  stopImmediatePropagation(): void
  initEvent(type: string, bubbles?: boolean, cancelable?: boolean): void
  readonly NONE: 0
  readonly CAPTURING_PHASE: 1
  readonly AT_TARGET: 2
  readonly BUBBLING_PHASE: 3
  static readonly NONE: 0
  static readonly CAPTURING_PHASE: 1
  static readonly AT_TARGET: 2
  static readonly BUBBLING_PHASE: 3
}

interface CustomEventInit<T = any> extends EventInit {
  detail?: T
}

declare class CustomEvent<T = any> extends Event {
  constructor(type: string, eventInitDict?: CustomEventInit<T>)
  readonly detail: T
}

interface EventListener {
  (evt: Event): void
}

interface EventListenerObject {
  handleEvent(object: Event): void
}

type EventListenerOrEventListenerObject = EventListener | EventListenerObject

interface EventListenerOptions {
  capture?: boolean
}

interface AddEventListenerOptions extends EventListenerOptions {
  once?: boolean
  passive?: boolean
  signal?: AbortSignal
}

declare class EventTarget {
  constructor()
  addEventListener(
    type: string,
    callback: EventListenerOrEventListenerObject | null,
    options?: AddEventListenerOptions | boolean,
  ): void
  removeEventListener(
    type: string,
    callback: EventListenerOrEventListenerObject | null,
    options?: EventListenerOptions | boolean,
  ): void
  dispatchEvent(event: Event): boolean
}

declare class DOMException extends Error {
  constructor(message?: string, name?: string)
  readonly name: string
  readonly message: string
  readonly code: number
  static readonly INDEX_SIZE_ERR: 1
  static readonly DOMSTRING_SIZE_ERR: 2
  static readonly HIERARCHY_REQUEST_ERR: 3
  static readonly WRONG_DOCUMENT_ERR: 4
  static readonly INVALID_CHARACTER_ERR: 5
  static readonly NO_DATA_ALLOWED_ERR: 6
  static readonly NO_MODIFICATION_ALLOWED_ERR: 7
  static readonly NOT_FOUND_ERR: 8
  static readonly NOT_SUPPORTED_ERR: 9
  static readonly INUSE_ATTRIBUTE_ERR: 10
  static readonly INVALID_STATE_ERR: 11
  static readonly SYNTAX_ERR: 12
  static readonly INVALID_MODIFICATION_ERR: 13
  static readonly NAMESPACE_ERR: 14
  static readonly INVALID_ACCESS_ERR: 15
  static readonly VALIDATION_ERR: 16
  static readonly TYPE_MISMATCH_ERR: 17
  static readonly SECURITY_ERR: 18
  static readonly NETWORK_ERR: 19
  static readonly ABORT_ERR: 20
  static readonly URL_MISMATCH_ERR: 21
  static readonly QUOTA_EXCEEDED_ERR: 22
  static readonly TIMEOUT_ERR: 23
  static readonly INVALID_NODE_TYPE_ERR: 24
  static readonly DATA_CLONE_ERR: 25
}

interface AbortSignalEventMap {
  abort: Event
}

declare class AbortSignal extends EventTarget {
  private constructor()
  readonly aborted: boolean
  readonly reason: unknown
  onabort: ((this: AbortSignal, event: Event) => unknown) | null
  throwIfAborted(): void
  addEventListener<K extends keyof AbortSignalEventMap>(
    type: K,
    callback: ((this: AbortSignal, event: AbortSignalEventMap[K]) => unknown) | null,
    options?: AddEventListenerOptions | boolean,
  ): void
  addEventListener(
    type: string,
    callback: EventListenerOrEventListenerObject | null,
    options?: AddEventListenerOptions | boolean,
  ): void
  removeEventListener<K extends keyof AbortSignalEventMap>(
    type: K,
    callback: ((this: AbortSignal, event: AbortSignalEventMap[K]) => unknown) | null,
    options?: EventListenerOptions | boolean,
  ): void
  removeEventListener(
    type: string,
    callback: EventListenerOrEventListenerObject | null,
    options?: EventListenerOptions | boolean,
  ): void
  static abort(reason?: unknown): AbortSignal
  static timeout(milliseconds: number): AbortSignal
  static any(signals: Iterable<AbortSignal>): AbortSignal
}

declare class AbortController {
  constructor()
  readonly signal: AbortSignal
  abort(reason?: unknown): void
}

declare class URL {
  constructor(url: string | URL, base?: string | URL)
  href: string
  readonly origin: string
  protocol: string
  username: string
  password: string
  host: string
  hostname: string
  port: string
  pathname: string
  search: string
  readonly searchParams: URLSearchParams
  hash: string
  toString(): string
  toJSON(): string
  static canParse(url: string | URL, base?: string | URL): boolean
  static parse(url: string | URL, base?: string | URL): URL | null
}

interface URLSearchParamsIterator<T> extends IteratorObject<T, BuiltinIteratorReturn, unknown> {
  [Symbol.iterator](): URLSearchParamsIterator<T>
}

declare class URLSearchParams {
  constructor(
    init?: Iterable<readonly [string, string]> | readonly (readonly string[])[] | Record<string, string> | string | URLSearchParams,
  )
  readonly size: number
  append(name: string, value: string): void
  delete(name: string, value?: string): void
  get(name: string): string | null
  getAll(name: string): string[]
  has(name: string, value?: string): boolean
  set(name: string, value: string): void
  sort(): void
  forEach(callback: (value: string, name: string, parent: URLSearchParams) => void, thisArg?: unknown): void
  entries(): URLSearchParamsIterator<[string, string]>
  keys(): URLSearchParamsIterator<string>
  values(): URLSearchParamsIterator<string>
  [Symbol.iterator](): URLSearchParamsIterator<[string, string]>
  toString(): string
}

type Transferable = ArrayBuffer

interface StructuredSerializeOptions {
  transfer?: Transferable[]
}

declare function structuredClone<T = any>(value: T, options?: StructuredSerializeOptions): T
declare function reportError(error: unknown): void

type BlobPart = BufferSource | Blob | string

interface BlobPropertyBag {
  type?: string
  endings?: 'transparent' | 'native'
}

declare class Blob {
  constructor(blobParts?: Iterable<BlobPart>, options?: BlobPropertyBag)
  readonly size: number
  readonly type: string
  slice(start?: number, end?: number, contentType?: string): Blob
  arrayBuffer(): Promise<ArrayBuffer>
  bytes(): Promise<Uint8Array>
  text(): Promise<string>
  stream(): ReadableStream<Uint8Array>
}

interface FilePropertyBag extends BlobPropertyBag {
  lastModified?: number
}

declare class File extends Blob {
  constructor(fileBits: Iterable<BlobPart>, fileName: string, options?: FilePropertyBag)
  readonly name: string
  readonly lastModified: number
  readonly webkitRelativePath: string
}

type FormDataEntryValue = File | string

declare class FormData {
  constructor()
  append(name: string, value: string | Blob | BufferSource, fileName?: string): void
  delete(name: string): void
  get(name: string): FormDataEntryValue | null
  getAll(name: string): FormDataEntryValue[]
  has(name: string): boolean
  set(name: string, value: string | Blob | BufferSource, fileName?: string): void
  forEach(callback: (value: FormDataEntryValue, key: string, parent: FormData) => void, thisArg?: unknown): void
  entries(): IterableIterator<[string, FormDataEntryValue]>
  keys(): IterableIterator<string>
  values(): IterableIterator<FormDataEntryValue>
  [Symbol.iterator](): IterableIterator<[string, FormDataEntryValue]>
}

type HeadersInit = Iterable<readonly [string, string]> | Record<string, string> | Headers

declare class Headers {
  constructor(init?: HeadersInit)
  append(name: string, value: string): void
  delete(name: string): void
  get(name: string): string | null
  getSetCookie(): string[]
  has(name: string): boolean
  set(name: string, value: string): void
  forEach(callback: (value: string, key: string, parent: Headers) => void, thisArg?: unknown): void
  entries(): IterableIterator<[string, string]>
  keys(): IterableIterator<string>
  values(): IterableIterator<string>
  [Symbol.iterator](): IterableIterator<[string, string]>
}

type BodyInit = string | Blob | BufferSource | FormData | URLSearchParams | ReadableStream<Uint8Array>
type RequestRedirect = 'follow' | 'error' | 'manual'

interface RequestInit {
  method?: string
  headers?: HeadersInit
  body?: BodyInit | null
  signal?: AbortSignal | null
  redirect?: RequestRedirect
  timeout?: number
  maxSize?: number
  duplex?: 'half'
}

interface FetchInit extends RequestInit {}

declare class Request {
  constructor(input: string | URL | Request, init?: RequestInit)
  readonly url: string
  readonly method: string
  readonly headers: Headers
  readonly signal: AbortSignal
  readonly redirect: RequestRedirect
  readonly cache: 'default'
  readonly credentials: 'same-origin'
  readonly destination: ''
  readonly integrity: string
  readonly keepalive: boolean
  readonly mode: 'cors'
  readonly referrer: string
  readonly referrerPolicy: string
  readonly duplex: 'half'
  readonly body: ReadableStream<Uint8Array> | null
  readonly bodyUsed: boolean
  clone(): Request
  arrayBuffer(): Promise<ArrayBuffer>
  blob(): Promise<Blob>
  bytes(): Promise<Uint8Array>
  formData(): Promise<FormData>
  json(): Promise<unknown>
  text(): Promise<string>
}

interface ResponseInit {
  status?: number
  statusText?: string
  headers?: HeadersInit
}

declare class Response {
  constructor(body?: BodyInit | null, init?: ResponseInit)
  static error(): Response
  static redirect(url: string | URL, status?: 301 | 302 | 303 | 307 | 308): Response
  static json(data: unknown, init?: ResponseInit): Response
  readonly type: 'default' | 'error'
  readonly url: string
  readonly redirected: boolean
  readonly status: number
  readonly ok: boolean
  readonly statusText: string
  readonly headers: Headers
  readonly body: ReadableStream<Uint8Array> | null
  readonly bodyUsed: boolean
  clone(): Response
  arrayBuffer(): Promise<ArrayBuffer>
  blob(): Promise<Blob>
  bytes(): Promise<Uint8Array>
  formData(): Promise<FormData>
  json(): Promise<unknown>
  text(): Promise<string>
}

type FetchResponse = Response

declare function fetch(input: string | URL | Request, init?: RequestInit): Promise<Response>
)ts" R"ts(
interface QueuingStrategy<T = any> {
  highWaterMark?: number
  size?: (chunk: T) => number
}

declare class CountQueuingStrategy {
  constructor(init: { highWaterMark: number })
  readonly highWaterMark: number
  readonly size: (chunk: unknown) => 1
}

declare class ByteLengthQueuingStrategy {
  constructor(init: { highWaterMark: number })
  readonly highWaterMark: number
  readonly size: (chunk: ArrayBufferView) => number
}

interface UnderlyingSource<R = any> {
  type?: 'bytes'
  start?(controller: ReadableStreamDefaultController<R>): void | PromiseLike<void>
  pull?(controller: ReadableStreamDefaultController<R>): void | PromiseLike<void>
  cancel?(reason?: unknown): void | PromiseLike<void>
}

declare class ReadableStreamDefaultController<R = any> {
  private constructor()
  readonly desiredSize: number | null
  readonly byobRequest: null
  close(): void
  enqueue(chunk: R): void
  error(error?: unknown): void
}

type ReadableStreamReadResult<T> = { done: false, value: T } | { done: true, value: undefined }

declare class ReadableStreamDefaultReader<R = any> {
  constructor(stream: ReadableStream<R>)
  readonly closed: Promise<void>
  read(): Promise<ReadableStreamReadResult<R>>
  releaseLock(): void
  cancel(reason?: unknown): Promise<void>
}

interface StreamPipeOptions {
  preventClose?: boolean
  preventAbort?: boolean
  preventCancel?: boolean
  signal?: AbortSignal
}

interface ReadableWritablePair<R = any, W = any> {
  readable: ReadableStream<R>
  writable: WritableStream<W>
}

declare class ReadableStream<R = any> {
  constructor(source?: UnderlyingSource<R>, strategy?: QueuingStrategy<R>)
  static from<T>(iterable: Iterable<T | PromiseLike<T>> | AsyncIterable<T>): ReadableStream<T>
  readonly locked: boolean
  cancel(reason?: unknown): Promise<void>
  getReader(): ReadableStreamDefaultReader<R>
  pipeThrough<T>(transform: ReadableWritablePair<T, R>, options?: StreamPipeOptions): ReadableStream<T>
  pipeTo(destination: WritableStream<R>, options?: StreamPipeOptions): Promise<void>
  tee(): [ReadableStream<R>, ReadableStream<R>]
  values(options?: { preventCancel?: boolean }): AsyncIterableIterator<R>
  [Symbol.asyncIterator](options?: { preventCancel?: boolean }): AsyncIterableIterator<R>
}

interface UnderlyingSink<W = any> {
  start?(controller: WritableStreamDefaultController): void | PromiseLike<void>
  write?(chunk: W, controller: WritableStreamDefaultController): void | PromiseLike<void>
  close?(): void | PromiseLike<void>
  abort?(reason?: unknown): void | PromiseLike<void>
}

declare class WritableStreamDefaultController {
  private constructor()
  readonly signal: AbortSignal
  error(error?: unknown): void
}

declare class WritableStreamDefaultWriter<W = any> {
  constructor(stream: WritableStream<W>)
  readonly closed: Promise<void>
  readonly ready: Promise<void>
  readonly desiredSize: number | null
  write(chunk?: W): Promise<void>
  close(): Promise<void>
  abort(reason?: unknown): Promise<void>
  releaseLock(): void
}

declare class WritableStream<W = any> {
  constructor(sink?: UnderlyingSink<W>, strategy?: QueuingStrategy<W>)
  readonly locked: boolean
  abort(reason?: unknown): Promise<void>
  close(): Promise<void>
  getWriter(): WritableStreamDefaultWriter<W>
}

interface Transformer<I = any, O = any> {
  start?(controller: TransformStreamDefaultController<O>): void | PromiseLike<void>
  transform?(chunk: I, controller: TransformStreamDefaultController<O>): void | PromiseLike<void>
  flush?(controller: TransformStreamDefaultController<O>): void | PromiseLike<void>
  cancel?(reason?: unknown): void | PromiseLike<void>
}

declare class TransformStreamDefaultController<O = any> {
  private constructor()
  readonly desiredSize: number | null
  enqueue(chunk?: O): void
  error(reason?: unknown): void
  terminate(): void
}

declare class TransformStream<I = any, O = any> {
  constructor(
    transformer?: Transformer<I, O>,
    writableStrategy?: QueuingStrategy<I>,
    readableStrategy?: QueuingStrategy<O>,
  )
  readonly readable: ReadableStream<O>
  readonly writable: WritableStream<I>
}

declare class TextDecoderStream {
  constructor(label?: string, options?: { fatal?: boolean, ignoreBOM?: boolean })
  readonly encoding: 'utf-8'
  readonly fatal: boolean
  readonly ignoreBOM: boolean
  readonly readable: ReadableStream<string>
  readonly writable: WritableStream<BufferSource>
}

declare class TextEncoderStream {
  constructor()
  readonly encoding: 'utf-8'
  readonly readable: ReadableStream<Uint8Array>
  readonly writable: WritableStream<string>
}
)ts");

constexpr auto kReadBuffer = qint64(1024 * 1024);
constexpr auto kMaxChunk = qint64(256 * 1024);
constexpr auto kMaxRedirects = 20;

enum class FetchOp {
	Start,
	Read,
	Cancel,
};

[[nodiscard]] bool RedirectStatus(int status) {
	return (status == 301)
		|| (status == 302)
		|| (status == 303)
		|| (status == 305)
		|| (status == 307)
		|| (status == 308);
}

[[nodiscard]] bool TransportError(QNetworkReply::NetworkError error) {
	const auto code = int(error);
	return code && (code < 200 || (code >= 300 && code < 400));
}

[[nodiscard]] QByteArray HeaderBytes(const QString &text) {
	for (const auto ch : text) {
		if (ch.unicode() > 255) {
			return text.toUtf8();
		}
	}
	return text.toLatin1();
}

[[nodiscard]] std::optional<qint64> ReadLimit(
		JSContext *ctx,
		JSValueConst value,
		const char *name,
		const char *unit) {
	auto number = double();
	if (!JS_IsNumber(value)
		|| JS_ToFloat64(ctx, &number, value)
		|| number < 0.
		|| !std::isfinite(number)) {
		JS_ThrowTypeError(
			ctx,
			"fetch: %s is a number of %s, 0 for no limit",
			name,
			unit);
		return std::nullopt;
	}
	return qint64(std::min(number, 9007199254740991.));
}

class FetchClient final : public base::has_weak_ptr {
public:
	using Allows = Fn<bool(const std::string &host)>;

	FetchClient(not_null<Instance*> owner, Allows allows);
	~FetchClient();

	[[nodiscard]] int start(
		FetchRequest request,
		Fn<void(FetchHead)> head,
		Fn<void(FetchError)> fail);
	void read(int id, bool all, Fn<void(FetchChunk)> done);
	void cancel(int id);

private:
	struct Transfer {
		QPointer<QNetworkReply> reply;
		QString url;
		QUrl current;
		QByteArray method;
		std::vector<std::pair<QByteArray, QByteArray>> headers;
		QByteArray body;
		int hops = 0;
		qint64 maxSize = 0;
		qint64 timeout = 0;
		bool follow = true;
		bool redirectError = false;
		Fn<void(FetchHead)> head;
		Fn<void(FetchError)> fail;
		Fn<void(FetchChunk)> waiting;
		QByteArray collected;
		bool all = false;
		bool headDone = false;
		bool finished = false;
		bool redirected = false;
		bool large = false;
		std::optional<FetchError> error;
	};

	[[nodiscard]] Transfer *find(int id) const;
	void send(int id);
	void redirect(int id);
	void refuse(int id, FetchError error);
	void progress(int id, qint64 received);
	void arrived(int id);
	void finish(int id);
	[[nodiscard]] bool deliverHead(int id);
	void pump(int id);
	void erase(int id);
	[[nodiscard]] FetchError failure(const Transfer &transfer) const;

	const not_null<Instance*> _owner;
	const Allows _allows;
	std::unique_ptr<QNetworkAccessManager> _network;
	std::map<int, std::unique_ptr<Transfer>> _transfers;
	int _next = 0;

};

[[nodiscard]] std::map<Instance*, FetchClient*> &Clients() {
	static auto result = std::map<Instance*, FetchClient*>();
	return result;
}

FetchClient::FetchClient(not_null<Instance*> owner, Allows allows)
: _owner(owner)
, _allows(std::move(allows)) {
}

FetchClient::~FetchClient() {
	Clients().erase(_owner.get());
	for (const auto &[id, transfer] : _transfers) {
		if (const auto reply = transfer->reply.data()) {
			reply->disconnect();
			reply->abort();
		}
	}
	if (_network) {
		_network.release()->deleteLater();
	}
}

int FetchClient::start(
		FetchRequest request,
		Fn<void(FetchHead)> head,
		Fn<void(FetchError)> fail) {
	if (!_network) {
		_network = std::make_unique<QNetworkAccessManager>();
	}
	const auto id = ++_next;
	auto transfer = std::make_unique<Transfer>();
	transfer->url = request.url.toString();
	transfer->current = request.url;
	transfer->method = request.method;
	transfer->headers = std::move(request.headers);
	transfer->body = std::move(request.body);
	transfer->maxSize = request.maxSize;
	transfer->timeout = request.timeout;
	transfer->follow = request.follow;
	transfer->redirectError = request.redirectError;
	transfer->head = std::move(head);
	transfer->fail = std::move(fail);
	_transfers.emplace(id, std::move(transfer));
	send(id);
	return id;
}

void FetchClient::send(int id) {
	const auto transfer = find(id);
	if (!transfer) {
		return;
	}
	auto prepared = QNetworkRequest(transfer->current);
	for (const auto &[name, value] : transfer->headers) {
		prepared.setRawHeader(name, value);
	}
	prepared.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::ManualRedirectPolicy);
	prepared.setTransferTimeout(std::chrono::milliseconds(std::min(
		transfer->timeout,
		qint64(std::numeric_limits<int>::max()))));
	const auto reply = _network->sendCustomRequest(
		prepared,
		transfer->method,
		transfer->body);
	reply->setReadBufferSize(kReadBuffer);
	transfer->reply = reply;
	QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [=] {
		arrived(id);
	});
	QObject::connect(reply, &QNetworkReply::readyRead, reply, [=] {
		arrived(id);
	});
	QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [=](
			qint64 received,
			qint64 total) {
		progress(id, received);
	});
	QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
		finish(id);
	});
}

void FetchClient::read(int id, bool all, Fn<void(FetchChunk)> done) {
	const auto transfer = find(id);
	if (!transfer || !transfer->headDone || transfer->waiting) {
		crl::on_main(this, [=] {
			done({ .error = FetchError{
				u"fetch: the body was already read or cancelled"_q,
			} });
		});
		return;
	}
	transfer->all = all;
	transfer->waiting = std::move(done);
	crl::on_main(this, [=] {
		pump(id);
	});
}

void FetchClient::cancel(int id) {
	const auto i = _transfers.find(id);
	if (i == end(_transfers)) {
		return;
	}
	auto transfer = std::move(i->second);
	_transfers.erase(i);
	if (const auto reply = transfer->reply.data()) {
		reply->disconnect();
		reply->abort();
		reply->deleteLater();
	}
	auto fail = std::move(transfer->fail);
	auto waiting = std::move(transfer->waiting);
	if (fail || waiting) {
		crl::on_main(this, [=] {
			const auto error = FetchError{ u"fetch: aborted"_q };
			if (fail) {
				fail(error);
			}
			if (waiting) {
				waiting({ .error = error });
			}
		});
	}
}

FetchClient::Transfer *FetchClient::find(int id) const {
	const auto i = _transfers.find(id);
	return (i != end(_transfers)) ? i->second.get() : nullptr;
}

void FetchClient::refuse(int id, FetchError error) {
	const auto transfer = find(id);
	if (!transfer) {
		return;
	}
	auto fail = base::take(transfer->fail);
	erase(id);
	if (fail) {
		fail(std::move(error));
	}
}

void FetchClient::redirect(int id) {
	const auto transfer = find(id);
	const auto reply = transfer ? transfer->reply.data() : nullptr;
	if (!reply) {
		return;
	}
	const auto status = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();
	const auto from = reply->url();
	const auto target = from.resolved(
		QUrl(QString::fromLatin1(reply->rawHeader("Location"))));
	reply->disconnect();
	reply->abort();
	reply->deleteLater();
	transfer->reply = nullptr;
	const auto scheme = target.scheme().toLower();
	const auto host = target.host().toLower();
	if (!target.isValid()
		|| (scheme != u"http"_q && scheme != u"https"_q)
		|| host.isEmpty()) {
		refuse(id, { u"fetch: the redirect to %1 is not http or https"_q.arg(
			target.toString()) });
		return;
	} else if (from.scheme().toLower() == u"https"_q && scheme == u"http"_q) {
		refuse(id, { u"fetch: the redirect from https to %1 is refused"_q.arg(
			target.toString()) });
		return;
	} else if (!_allows(host.toStdString())) {
		refuse(id, {
			u"fetch: the redirect to %1 needs the grant fetch(%2)"_q.arg(
				target.toString(),
				host),
			u"fetch(%1)"_q.arg(host),
		});
		return;
	} else if (++transfer->hops > kMaxRedirects) {
		refuse(id, { u"fetch: %1 redirects too many times"_q.arg(
			transfer->url) });
		return;
	}
	const auto drop = [&](std::initializer_list<const char*> names) {
		transfer->headers.erase(ranges::remove_if(
			transfer->headers,
			[&](const auto &pair) {
				const auto lower = pair.first.toLower();
				return ranges::any_of(names, [&](const char *name) {
					return lower == name;
				});
			}), end(transfer->headers));
	};
	const auto post = (transfer->method == "POST");
	const auto keep = (transfer->method == "GET")
		|| (transfer->method == "HEAD");
	if (((status == 301 || status == 302) && post)
		|| (status == 303 && !keep)) {
		transfer->method = "GET";
		transfer->body = QByteArray();
		drop({
			"content-type",
			"content-length",
			"content-encoding",
			"content-language",
			"content-location",
		});
	}
	const auto port = [](const QUrl &url) {
		return url.port(url.scheme().toLower() == u"https"_q ? 443 : 80);
	};
	if (from.scheme().toLower() != scheme
		|| from.host().toLower() != host
		|| port(from) != port(target)) {
		drop({ "authorization", "cookie", "proxy-authorization" });
	}
	transfer->current = target;
	transfer->redirected = true;
	send(id);
}

void FetchClient::progress(int id, qint64 received) {
	const auto transfer = find(id);
	const auto reply = transfer ? transfer->reply.data() : nullptr;
	if (reply
		&& !transfer->large
		&& transfer->maxSize > 0
		&& received > transfer->maxSize) {
		transfer->large = true;
		reply->abort();
	}
}

void FetchClient::arrived(int id) {
	const auto transfer = find(id);
	const auto reply = transfer ? transfer->reply.data() : nullptr;
	if (!reply || transfer->finished) {
		return;
	} else if (!transfer->headDone) {
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (!status) {
			return;
		} else if (transfer->follow
			&& RedirectStatus(status)
			&& reply->hasRawHeader("Location")) {
			redirect(id);
			return;
		} else if (!deliverHead(id)) {
			return;
		}
	}
	pump(id);
}

void FetchClient::finish(int id) {
	const auto transfer = find(id);
	const auto reply = transfer ? transfer->reply.data() : nullptr;
	if (!reply) {
		return;
	}
	const auto status = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();
	if (!transfer->headDone
		&& transfer->follow
		&& RedirectStatus(status)
		&& reply->hasRawHeader("Location")
		&& !TransportError(reply->error())) {
		redirect(id);
		return;
	}
	transfer->finished = true;
	if (transfer->large
		|| TransportError(reply->error())
		|| !status) {
		transfer->error = failure(*transfer);
	}
	if (!transfer->headDone) {
		if (transfer->error) {
			auto fail = base::take(transfer->fail);
			const auto error = *transfer->error;
			erase(id);
			if (fail) {
				fail(error);
			}
			return;
		} else if (!deliverHead(id)) {
			return;
		}
	}
	if (const auto still = find(id); still && still->error) {
		if (const auto stale = still->reply.data()) {
			stale->disconnect();
			stale->deleteLater();
		}
		still->reply = nullptr;
		still->collected = QByteArray();
	}
	pump(id);
}

bool FetchClient::deliverHead(int id) {
	const auto transfer = find(id);
	const auto reply = transfer ? transfer->reply.data() : nullptr;
	if (!reply) {
		return false;
	}
	const auto status = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();
	if (transfer->redirectError
		&& RedirectStatus(status)
		&& reply->hasRawHeader("Location")) {
		auto fail = base::take(transfer->fail);
		const auto url = transfer->url;
		erase(id);
		if (fail) {
			fail({ u"fetch: %1 redirects, and redirect is 'error'"_q.arg(url) });
		}
		return false;
	} else if (transfer->maxSize > 0) {
		auto known = false;
		const auto length = reply->header(
			QNetworkRequest::ContentLengthHeader).toLongLong(&known);
		if (known && length > transfer->maxSize) {
			transfer->large = true;
			auto fail = base::take(transfer->fail);
			const auto error = failure(*transfer);
			erase(id);
			if (fail) {
				fail(error);
			}
			return false;
		}
	}
	auto head = FetchHead{
		.status = status,
		.statusText = reply->attribute(
			QNetworkRequest::HttpReasonPhraseAttribute).toString(),
		.url = reply->url().toString(),
		.redirected = transfer->redirected,
	};
	for (const auto &pair : reply->rawHeaderPairs()) {
		head.headers.push_back(pair);
	}
	transfer->headDone = true;
	transfer->fail = nullptr;
	auto callback = base::take(transfer->head);
	const auto weak = base::make_weak(this);
	if (callback) {
		callback(std::move(head));
	}
	return weak && find(id);
}

void FetchClient::pump(int id) {
	const auto transfer = find(id);
	if (!transfer || !transfer->headDone || !transfer->waiting) {
		return;
	}
	const auto reply = transfer->reply.data();
	auto chunk = FetchChunk();
	if (transfer->error) {
		chunk.error = transfer->error;
	} else if (transfer->all) {
		if (reply) {
			transfer->collected += reply->readAll();
		}
		if (!transfer->finished) {
			return;
		}
		chunk.bytes = base::take(transfer->collected);
		chunk.done = true;
	} else if (reply && reply->bytesAvailable() > 0) {
		chunk.bytes = reply->read(kMaxChunk);
	} else if (!transfer->finished) {
		return;
	} else {
		chunk.done = true;
	}
	auto done = base::take(transfer->waiting);
	if (chunk.done || chunk.error) {
		erase(id);
	}
	done(std::move(chunk));
}

void FetchClient::erase(int id) {
	const auto i = _transfers.find(id);
	if (i == end(_transfers)) {
		return;
	}
	if (const auto reply = i->second->reply.data()) {
		reply->disconnect();
		if (!reply->isFinished()) {
			reply->abort();
		}
		reply->deleteLater();
	}
	_transfers.erase(i);
}

FetchError FetchClient::failure(const Transfer &transfer) const {
	const auto reply = transfer.reply.data();
	if (transfer.large) {
		return {
			u"fetch: the response is over %1 bytes"_q.arg(transfer.maxSize),
		};
	} else if (reply
		&& reply->error() == QNetworkReply::OperationCanceledError
		&& transfer.timeout > 0) {
		return {
			u"fetch: no data for %1 ms"_q.arg(transfer.timeout),
		};
	}
	return {
		u"fetch failed: "_q
			+ (reply ? reply->errorString() : u"fetch: the request is gone"_q),
	};
}

[[nodiscard]] FetchClient *FindClient(not_null<Instance*> instance) {
	const auto &all = Clients();
	const auto i = all.find(instance.get());
	return (i != end(all)) ? i->second : nullptr;
}

[[nodiscard]] not_null<FetchClient*> ClientOf(not_null<Instance*> instance) {
	if (const auto found = FindClient(instance)) {
		return found;
	}
	const auto weak = base::make_weak(instance.get());
	const auto result = ScriptLifetime(instance).make_state<FetchClient>(
		instance,
		[=](const std::string &host) {
			const auto strong = weak.get();
			return strong
				&& strong->permissions().allows(Capability::Fetch, host);
		});
	Clients().emplace(instance.get(), result);
	return result;
}

[[nodiscard]] std::optional<int> ReadId(
		JSContext *ctx,
		int argc,
		JSValueConst *argv) {
	auto id = int32_t();
	if (argc < 1 || !JS_IsNumber(argv[0]) || JS_ToInt32(ctx, &id, argv[0])) {
		JS_ThrowTypeError(ctx, "fetch: a body needs its id");
		return std::nullopt;
	}
	return id;
}

JSValue NativeFetch(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = Instance::From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	switch (FetchOp(magic)) {
	case FetchOp::Start: {
		auto request = ReadFetchRequest(ctx, argc, argv);
		if (!request) {
			return JS_EXCEPTION;
		} else if (const auto refusal = FetchRefusal(instance, request->url)) {
			return ThrowTeleError(
				ctx,
				"not-granted",
				refusal->message,
				refusal->grant);
		}
		auto made = NewPending(ctx);
		if (JS_IsException(made.second)) {
			return made.second;
		}
		const auto pending = made.first;
		const auto id = FetchStart(instance, std::move(*request), [=](
				FetchHead head) {
			Resolve(pending, [=](JSContext *ctx) {
				return MakeFetchHead(ctx, head);
			});
		}, [=](FetchError error) {
			RejectWith(pending, [=](JSContext *ctx) {
				return MakeFetchError(ctx, error);
			});
		});
		auto result = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, result, "id", JS_NewInt32(ctx, id));
		JS_SetPropertyStr(ctx, result, "head", made.second);
		return result;
	}
	case FetchOp::Read: {
		const auto id = ReadId(ctx, argc, argv);
		if (!id) {
			return JS_EXCEPTION;
		}
		const auto all = (argc > 1) && (JS_ToBool(ctx, argv[1]) > 0);
		auto made = NewPending(ctx);
		if (JS_IsException(made.second)) {
			return made.second;
		}
		const auto pending = made.first;
		FetchRead(instance, *id, all, [=](FetchChunk chunk) {
			if (chunk.error) {
				RejectWith(pending, [=](JSContext *ctx) {
					return MakeFetchError(ctx, *chunk.error);
				});
			} else {
				Resolve(pending, [=](JSContext *ctx) {
					return MakeFetchChunk(ctx, chunk, all);
				});
			}
		});
		return made.second;
	}
	case FetchOp::Cancel: {
		const auto id = ReadId(ctx, argc, argv);
		if (!id) {
			return JS_EXCEPTION;
		}
		FetchCancel(instance, *id);
		return JS_UNDEFINED;
	}
	}
	return JS_UNDEFINED;
}

} // namespace

std::optional<FetchRequest> ReadFetchRequest(
		JSContext *ctx,
		int argc,
		JSValueConst *argv) {
	const auto arg = [&](int index) -> JSValueConst {
		return (index < argc) ? argv[index] : JS_UNDEFINED;
	};
	if (!JS_IsString(arg(0))) {
		JS_ThrowTypeError(ctx, "fetch needs a url string");
		return std::nullopt;
	}
	auto result = FetchRequest();
	result.url = QUrl(FromStd(ToStd(ctx, arg(0))));
	const auto scheme = result.url.scheme().toLower();
	if (!result.url.isValid()
		|| (scheme != u"http"_q && scheme != u"https"_q)
		|| result.url.host().isEmpty()) {
		JS_ThrowTypeError(ctx, "fetch only takes http and https urls");
		return std::nullopt;
	}
	result.method = JS_IsString(arg(1))
		? QByteArray::fromStdString(ToStd(ctx, arg(1))).toUpper()
		: QByteArray("GET");
	if (JS_IsArray(arg(2))) {
		auto length = int64_t();
		if (JS_GetLength(ctx, arg(2), &length)) {
			return std::nullopt;
		}
		for (auto i = int64_t(); i != length; ++i) {
			auto pair = JS_GetPropertyInt64(ctx, arg(2), i);
			auto name = JS_GetPropertyUint32(ctx, pair, 0);
			auto value = JS_GetPropertyUint32(ctx, pair, 1);
			if (JS_IsString(name) && JS_IsString(value)) {
				result.headers.emplace_back(
					HeaderBytes(FromStd(ToStd(ctx, name))),
					HeaderBytes(FromStd(ToStd(ctx, value))));
			}
			JS_FreeValue(ctx, value);
			JS_FreeValue(ctx, name);
			JS_FreeValue(ctx, pair);
		}
	}
	if (!JS_IsUndefined(arg(3)) && !JS_IsNull(arg(3))) {
		auto bytes = BytesFrom(ctx, arg(3));
		if (!bytes) {
			JS_ThrowTypeError(ctx, "fetch: the body must be bytes");
			return std::nullopt;
		}
		result.body = std::move(*bytes);
	}
	const auto timeout = ReadLimit(ctx, arg(4), "timeout", "milliseconds");
	const auto maxSize = timeout
		? ReadLimit(ctx, arg(5), "maxSize", "bytes")
		: std::nullopt;
	if (!maxSize) {
		return std::nullopt;
	}
	result.timeout = *timeout;
	result.maxSize = *maxSize;
	const auto redirect = JS_IsString(arg(6))
		? ToStd(ctx, arg(6))
		: std::string("follow");
	if (redirect != "follow" && redirect != "error" && redirect != "manual") {
		JS_ThrowTypeError(
			ctx,
			"fetch: redirect is 'follow', 'error' or 'manual'");
		return std::nullopt;
	}
	result.follow = (redirect == "follow");
	result.redirectError = (redirect == "error");
	return result;
}

std::optional<FetchError> FetchRefusal(
		not_null<Instance*> instance,
		const QUrl &url) {
	const auto host = url.host().toLower().toStdString();
	if (instance->permissions().allows(Capability::Fetch, host)) {
		return std::nullopt;
	}
	const auto grant = GrantText(Capability::Fetch, host);
	return FetchError{
		u"%1 needs the grant '%2'"_q.arg(u"fetch(%1)"_q.arg(url.toString()), grant),
		grant,
	};
}

JSValue MakeFetchHead(JSContext *ctx, const FetchHead &head) {
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, result, "status", JS_NewInt32(ctx, head.status));
	JS_SetPropertyStr(ctx, result, "statusText", NewString(ctx, head.statusText));
	JS_SetPropertyStr(ctx, result, "url", NewString(ctx, head.url));
	JS_SetPropertyStr(
		ctx,
		result,
		"redirected",
		JS_NewBool(ctx, head.redirected));
	auto headers = JS_NewArray(ctx);
	auto index = uint32_t();
	for (const auto &[name, value] : head.headers) {
		auto pair = JS_NewArray(ctx);
		JS_SetPropertyUint32(
			ctx,
			pair,
			0,
			NewString(ctx, QString::fromLatin1(name)));
		JS_SetPropertyUint32(
			ctx,
			pair,
			1,
			NewString(ctx, QString::fromLatin1(value)));
		JS_SetPropertyUint32(ctx, headers, index++, pair);
	}
	JS_SetPropertyStr(ctx, result, "headers", headers);
	return result;
}

JSValue MakeFetchError(JSContext *ctx, const FetchError &error) {
	if (!error.grant.isEmpty()) {
		return MakeTeleError(ctx, "not-granted", error.message, error.grant);
	}
	JS_ThrowTypeError(ctx, "%s", error.message.toUtf8().constData());
	return JS_GetException(ctx);
}

JSValue MakeFetchChunk(JSContext *ctx, const FetchChunk &chunk, bool all) {
	return (chunk.done && !all) ? JS_NULL : NewBytes(ctx, chunk.bytes);
}

int FetchStart(
		not_null<Instance*> instance,
		FetchRequest request,
		Fn<void(FetchHead)> head,
		Fn<void(FetchError)> fail) {
	return ClientOf(instance)->start(
		std::move(request),
		std::move(head),
		std::move(fail));
}

void FetchRead(
		not_null<Instance*> instance,
		int id,
		bool all,
		Fn<void(FetchChunk)> done) {
	if (const auto client = FindClient(instance)) {
		client->read(id, all, std::move(done));
	} else {
		crl::on_main([=] {
			done({ .error = FetchError{ u"fetch: the script was stopped"_q } });
		});
	}
}

void FetchCancel(not_null<Instance*> instance, int id) {
	if (const auto client = FindClient(instance)) {
		client->cancel(id);
	}
}

void AddWebNatives(JSContext *ctx, JSValueConst natives) {
	AddNatives(ctx, natives, {
		{ "fetchStart", NativeFetch, 7, int(FetchOp::Start) },
		{ "fetchRead", NativeFetch, 2, int(FetchOp::Read) },
		{ "fetchCancel", NativeFetch, 1, int(FetchOp::Cancel) },
	});
}

std::string_view WebTypings() {
	return kTypings;
}

} // namespace Tele::Scripting
