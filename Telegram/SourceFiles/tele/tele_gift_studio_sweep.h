#pragma once

#include "base/weak_ptr.h"
#include "tele/tele_gift_studio_render.h"

namespace Tele::GiftStudio {

enum class SweepKind {
	Backdrops,
	Symbols,
	Models,
};

enum class SweepOutput {
	Folder,
	Sheet,
};

struct SweepSource {
	QString collection;
	Parts parts;
	int model = 0;
	int backdrop = 0;
	int symbol = 0;
	QByteArray modelJson;
	QByteArray symbolJson;
	Texts texts;
	Options options;
	Motion motion;
	int frame = 0;
};

class Sweep final : public base::has_weak_ptr {
public:
	Sweep(
		SweepSource source,
		SweepKind kind,
		SweepOutput output,
		QString target);
	~Sweep();

	void start(
		Fn<void(int done, int total)> progress,
		Fn<void(bool ok, QString text)> finished);
	void cancel();

	[[nodiscard]] int total() const;

private:
	struct Item {
		QString name;
		QString caption;
		QImage image;
	};

	void next();
	void render(int index, QByteArray json);
	void finish();
	void fail(QString text);
	[[nodiscard]] QString fileName(int index) const;
	[[nodiscard]] QImage sheet() const;

	SweepSource _source;
	SweepKind _kind = SweepKind::Backdrops;
	SweepOutput _output = SweepOutput::Folder;
	QString _target;
	Renderer _renderer;
	std::vector<Item> _items;
	base::flat_set<QString> _names;
	int _index = 0;
	int _saved = 0;
	bool _cancelled = false;
	Fn<void(int, int)> _progress;
	Fn<void(bool, QString)> _finished;

};

} // namespace Tele::GiftStudio
