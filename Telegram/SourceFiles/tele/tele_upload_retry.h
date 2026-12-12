#pragma once

namespace MTP {
class Error;
} // namespace MTP

namespace Tele {

inline constexpr auto kUploadPartRetries = 3;

[[nodiscard]] std::optional<int> MissingUploadPart(const MTP::Error &error);
[[nodiscard]] crl::time UploadPartRetryDelay(int retry);
[[nodiscard]] QByteArray ReadUploadPart(
	const QByteArray &content,
	const QString &path,
	int64 offset,
	int size);
void UploadPartFailed(const QString &name, const MTP::Error &error);

template <
	typename Entry,
	typename Request,
	typename Requests,
	typename Pending,
	typename Requeue>
[[nodiscard]] bool RetryUploadPart(
		Entry &entry,
		Request &&request,
		const MTP::Error &error,
		const Requests &requests,
		const Pending &pending,
		Requeue &&requeue) {
	if (++request.retries > kUploadPartRetries) {
		return false;
	}
	const auto missing = MissingUploadPart(error);
	if (!missing) {
		const auto delay = UploadPartRetryDelay(request.retries);
		requeue(std::move(request), delay);
		return true;
	}
	const auto part = *missing;
	const auto same = [&](const auto &other) {
		return (other.itemId == request.itemId)
			&& (other.docPart == request.docPart)
			&& (int(other.part) == part);
	};
	const auto flying = ranges::any_of(requests, [&](const auto &pair) {
		return same(pair.second);
	}) || ranges::any_of(pending, same);
	const auto sent = request.docPart
		? int(entry.docPartsSent)
		: int(entry.partsSent);
	if (part != int(request.part) && part >= 0 && part < sent && !flying) {
		auto bytes = request.docPart
			? ReadUploadPart(
				entry.file->content,
				entry.file->filepath,
				int64(part) * entry.docPartSize,
				entry.docPartSize)
			: entry.parts->at(part);
		if (bytes.isEmpty()) {
			return false;
		}
		if (request.docPart) {
			++entry.docPartsWaiting;
			entry.docSentSize -= bytes.size();
		} else {
			++entry.partsWaiting;
			entry.sentSize -= bytes.size();
		}
		auto resent = std::remove_cvref_t<Request>();
		resent.itemId = request.itemId;
		resent.bytes = std::move(bytes);
		resent.part = ushort(part);
		resent.docPart = request.docPart;
		resent.bigPart = request.bigPart;
		requeue(std::move(resent), crl::time(0));
	}
	requeue(std::move(request), crl::time(0));
	return true;
}

} // namespace Tele
