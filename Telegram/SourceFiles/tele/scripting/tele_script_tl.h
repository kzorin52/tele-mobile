#pragma once

#include <functional>

#include <quickjs.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace Tele::TlRuntime {
class Schema;
struct Combinator;
} // namespace Tele::TlRuntime

namespace Tele::Scripting {

[[nodiscard]] const TlRuntime::Schema &Schema();

[[nodiscard]] std::string CamelCase(std::string_view name);

[[nodiscard]] const TlRuntime::Combinator *CombinatorById(std::uint32_t id);
[[nodiscard]] std::uint32_t LeadingId(std::string_view bytes);
[[nodiscard]] std::string EncodeRpcError(int code, std::string_view type);

using ObjectFound = std::function<void(
	std::string_view type,
	std::string_view bytes)>;
bool ForEachObject(
	std::string_view bytes,
	std::string_view type,
	const ObjectFound &found);

[[nodiscard]] std::string MaskLoginCodes(std::string_view text);

struct DecodeFilter {
	bool sensitive = false;
	bool drafts = false;
};

struct Decoded {
	JSValue value = JS_UNDEFINED;
	std::string error;
	bool filtered = false;
};

[[nodiscard]] Decoded DecodeTl(
	JSContext *ctx,
	std::string_view bytes,
	std::string_view type,
	DecodeFilter filter = {});

struct Encoded {
	std::string bytes;
	std::string method;
	std::string resultType;
	std::string error;
};

[[nodiscard]] Encoded EncodeMethod(JSContext *ctx, JSValueConst value);
[[nodiscard]] Encoded EncodeTl(
	JSContext *ctx,
	JSValueConst value,
	std::string_view type);

} // namespace Tele::Scripting
