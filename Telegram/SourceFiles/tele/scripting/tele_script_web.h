#pragma once

#include "tele/scripting/tele_script_engine.h"

#include <QtCore/QUrl>

#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace Tele::Scripting {

class Instance;

struct FetchRequest {
	QUrl url;
	QByteArray method;
	std::vector<std::pair<QByteArray, QByteArray>> headers;
	QByteArray body;
	qint64 timeout = 0;
	qint64 maxSize = 0;
	bool follow = true;
	bool redirectError = false;
};

struct FetchHead {
	int status = 0;
	QString statusText;
	QString url;
	bool redirected = false;
	std::vector<std::pair<QByteArray, QByteArray>> headers;
};

struct FetchError {
	QString message;
	QString grant;
};

struct FetchChunk {
	QByteArray bytes;
	bool done = false;
	std::optional<FetchError> error;
};

[[nodiscard]] std::optional<FetchRequest> ReadFetchRequest(
	JSContext *ctx,
	int argc,
	JSValueConst *argv);
[[nodiscard]] std::optional<FetchError> FetchRefusal(
	not_null<Instance*> instance,
	const QUrl &url);
[[nodiscard]] JSValue MakeFetchHead(JSContext *ctx, const FetchHead &head);
[[nodiscard]] JSValue MakeFetchError(JSContext *ctx, const FetchError &error);
[[nodiscard]] JSValue MakeFetchChunk(
	JSContext *ctx,
	const FetchChunk &chunk,
	bool all);

int FetchStart(
	not_null<Instance*> instance,
	FetchRequest request,
	Fn<void(FetchHead)> head,
	Fn<void(FetchError)> fail);
void FetchRead(
	not_null<Instance*> instance,
	int id,
	bool all,
	Fn<void(FetchChunk)> done);
void FetchCancel(not_null<Instance*> instance, int id);

void AddWebNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view WebTypings();

} // namespace Tele::Scripting
