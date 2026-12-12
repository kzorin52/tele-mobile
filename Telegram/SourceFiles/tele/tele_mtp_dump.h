#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace Tele::MtpDump {

enum class Kind : unsigned char {
	Send,
	Recv,
	Other,
};

struct Entry {
	std::string stamp;
	std::string dc;
	std::string text;
	std::string name;
	std::vector<std::string> msgIds;
	std::vector<std::string> msgNames;
	std::vector<std::string> requestIds;
	std::vector<std::string> requestNames;
	long long line = 0;
	int size = 0;
	Kind kind = Kind::Other;
};

[[nodiscard]] std::vector<Entry> SplitEntries(
	std::string_view data,
	bool middle,
	std::size_t *consumed,
	std::size_t *lines);

class Schema final {
public:
	struct Param {
		std::string name;
		std::string type;
		std::string flag;
	};
	struct Constructor {
		std::uint32_t id = 0;
		std::vector<Param> params;
	};

	void add(std::string_view text);
	[[nodiscard]] const Constructor *find(std::string_view name) const;

private:
	std::map<std::string, Constructor, std::less<>> _constructors;

};

struct Serialized {
	std::string bytes;
	std::string error;
	int padded = 0;
};

void AppendJsonString(std::string &out, std::string_view value);
void AppendSummary(std::string &out, const Entry &entry);
void AppendDetail(
	std::string &out,
	const Entry &entry,
	const Schema &schema);
[[nodiscard]] Serialized Serialize(
	const Schema &schema,
	const Entry &entry,
	const std::vector<int> &path,
	bool primary);

[[nodiscard]] std::vector<std::string> SplitQuery(std::string_view query);
[[nodiscard]] bool Matches(
	const Entry &entry,
	const std::vector<std::string> &terms);

} // namespace Tele::MtpDump
