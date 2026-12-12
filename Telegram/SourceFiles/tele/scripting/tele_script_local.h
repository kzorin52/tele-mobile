#pragma once

class HistoryItem;
class QPainter;

namespace Main {
class Session;
} // namespace Main

namespace HistoryView {
class Element;
} // namespace HistoryView

namespace Ui {
struct ChatPaintContext;
} // namespace Ui

namespace Tele::Scripting {

class ScriptStorage;

class LocalMessages final {
public:
	LocalMessages(
		not_null<Main::Session*> session,
		not_null<ScriptStorage*> storage);
	~LocalMessages();

	struct Entry {
		int key = 0;
		std::string bytes;
		double opacity = 1.;
		bool persist = false;
	};

	void restore();
	[[nodiscard]] int add(
		std::string bytes,
		double opacity,
		bool persist,
		QString &error);
	[[nodiscard]] bool replace(
		int key,
		std::string bytes,
		double opacity,
		QString &error);
	bool remove(int key);
	[[nodiscard]] std::vector<Entry> list() const;

private:
	struct Local {
		FullMsgId id;
		std::string bytes;
		double opacity = 1.;
		bool persist = false;
	};

	[[nodiscard]] FullMsgId create(
		const std::string &bytes,
		double opacity,
		QString &error);
	void destroy(FullMsgId id);
	[[nodiscard]] bool save(int key, const Local &local);
	void removed(not_null<const HistoryItem*> item);

	const not_null<Main::Session*> _session;
	const not_null<ScriptStorage*> _storage;
	std::map<int, Local> _locals;
	int _key = 0;
	rpl::lifetime _lifetime;

};

[[nodiscard]] bool IsScriptLocal(not_null<const HistoryItem*> item);
[[nodiscard]] double LocalOpacity(not_null<const HistoryItem*> item);
void DrawElement(
	QPainter &p,
	not_null<const HistoryView::Element*> view,
	const Ui::ChatPaintContext &context);

} // namespace Tele::Scripting
