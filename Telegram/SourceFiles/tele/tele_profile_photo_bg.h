#pragma once

#include "base/weak_ptr.h"
#include "ui/image/image_location.h"
#include "ui/userpic_view.h"

class PeerData;

namespace style {
class palette;
} // namespace style

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Tele {

class ProfilePhotoBg final {
public:
	explicit ProfilePhotoBg(not_null<PeerData*> peer);

	[[nodiscard]] bool active() const;
	[[nodiscard]] QColor edgeColor() const;
	[[nodiscard]] QImage prepare(QSize size) const;
	[[nodiscard]] rpl::producer<> changes() const;

private:
	[[nodiscard]] bool refresh();
	void waitForLoad();

	const not_null<PeerData*> _peer;
	Ui::PeerUserpicView _view;
	InMemoryKey _key;
	QImage _blurred;
	mutable QImage _prepared;
	QColor _edge;
	rpl::event_stream<> _changes;
	rpl::lifetime _loading;
	rpl::lifetime _lifetime;

};

class ProfilePhotoBgFill final : public base::has_weak_ptr {
public:
	ProfilePhotoBgFill(
		not_null<Ui::RpWidget*> cover,
		not_null<ProfilePhotoBg*> bg,
		rpl::producer<> wrapChanges);
	~ProfilePhotoBgFill();

	void paintSeam(QPainter &p) const;
	[[nodiscard]] bool paintsIn(not_null<QWidget*> layer) const;
	void paintStrip(QPainter &p, QRect strip, bool rounded) const;

private:
	void refresh();
	void registerPalettes();
	void unregisterPalettes();
	void repaint();
	[[nodiscard]] std::optional<QColor> computeColor() const;

	const not_null<Ui::RpWidget*> _cover;
	const not_null<ProfilePhotoBg*> _bg;
	QWidget *_content = nullptr;
	std::optional<QColor> _color;
	std::unique_ptr<style::palette> _palette;
	int _version = -1;

	rpl::lifetime _lifetime;

};

[[nodiscard]] std::unique_ptr<ProfilePhotoBg> MakeProfilePhotoBg(
	not_null<PeerData*> peer,
	bool allowed);
[[nodiscard]] bool ProfilePhotoBgActive(const ProfilePhotoBg *bg);
[[nodiscard]] std::optional<QColor> ProfilePhotoBgEdge(
	const ProfilePhotoBg *bg);
[[nodiscard]] rpl::producer<> ProfilePhotoBgChanges(
	const ProfilePhotoBg *bg);
[[nodiscard]] std::unique_ptr<ProfilePhotoBgFill> MakeProfilePhotoBgFill(
	not_null<Ui::RpWidget*> cover,
	ProfilePhotoBg *bg,
	rpl::producer<> wrapChanges);
void PaintProfilePhotoBgSeam(QPainter &p, const ProfilePhotoBgFill *fill);
bool PaintProfilePhotoBgStrip(
	QPainter &p,
	not_null<QWidget*> layer,
	QRect strip,
	bool rounded);

} // namespace Tele
