#pragma once
// Widget set for the menu (oracle main_newgui.py:691-1498).
//
// Each control paints itself rather than leaning on QSS, because the design needs state
// colours on custom shapes (pill nav, switch, gear) that stylesheets cannot reach. Rows write
// through a shared context so a control never reaches into the window.

#include "core/config.h"
#include "gui/theme.h"

#include <nlohmann/json.hpp>

#include <QAbstractButton>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>
#include <initializer_list>

namespace clarity::gui {

// Shared row -> config plumbing.
struct RowContext {
    std::function<core::Config()> get;
    std::function<void(const char*, nlohmann::json)> set;
};

inline void write_bool(const RowContext& ctx, const char* key, bool on) { ctx.set(key, on); }

class Toggle : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(qreal offset READ offset WRITE set_offset)

public:
    explicit Toggle(bool checked = false, QWidget* parent = nullptr);
    qreal offset() const { return offset_; }
    void set_offset(qreal value);
    void set_quiet(bool on);   // set state without animating

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void animate(bool on);
    qreal offset_ = 0.0;
};

class PillButton : public QPushButton {
public:
    explicit PillButton(const QString& text, int width = 64, int height = 24,
                        bool accent = false, QWidget* parent = nullptr);
};

class IconButton : public QPushButton {
public:
    explicit IconButton(const QString& svg_body, int icon_size = 16, int box = 30,
                        QWidget* parent = nullptr);
    void set_active(bool on);

protected:
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    void apply();
    QString svg_;
    int icon_size_;
    bool hovered_ = false;
    bool active_ = false;
};

// Gradient scrim at the top or bottom of a scroll list.
class Fade : public QWidget {
public:
    explicit Fade(const QColor& colour, bool bottom = true, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QColor colour_;
    bool bottom_;
};

// label .......... [slider] value
class SliderRow : public QWidget {
public:
    SliderRow(RowContext ctx, const QString& label, const char* key, double lo, double hi,
              double step, const QString& format, bool integer, int cap_override = 0,
              QWidget* parent = nullptr);
    void refresh();

private:
    double to_real(int raw) const;
    RowContext ctx_;
    QString label_;
    const char* key_;
    QSlider* slider_;
    QLabel* value_;
    double lo_;
    double step_;
    bool integer_;
    QString format_;
};

class ComboRow : public QWidget {
public:
    ComboRow(RowContext ctx, const QString& label, const char* key, const QStringList& items,
             QWidget* parent = nullptr);
    virtual void refresh();

protected:
    virtual void changed(const QString& text);

    RowContext ctx_;
    QString label_;
    const char* key_;
    QComboBox* combo_;
    QLabel* label_widget_;
};

// changing these needs the runtime bounced (model / capture / input backend)
class RestartComboRow : public ComboRow {
public:
    using OnRestart = std::function<void()>;
    RestartComboRow(RowContext ctx, const QString& label, const char* key,
                    const QStringList& items, OnRestart on_restart, QWidget* parent = nullptr);

protected:
    void changed(const QString& text) override;

private:
    OnRestart on_restart_;
};

class EditRow : public QWidget {
public:
    EditRow(RowContext ctx, const QString& label, const char* key, bool numeric = false,
            QWidget* parent = nullptr);
    void refresh();

private:
    RowContext ctx_;
    const char* key_;
    QLineEdit* edit_;
};

class ToggleRow : public QWidget {
public:
    ToggleRow(RowContext ctx, const QString& label, const char* key, QWidget* parent = nullptr);
    virtual void refresh();

protected:
    RowContext ctx_;
    const char* key_;
    Toggle* toggle_;
    QLabel* label_;
};

class RestartToggleRow : public ToggleRow {
public:
    using OnRestart = std::function<void()>;
    RestartToggleRow(RowContext ctx, const QString& label, const char* key,
                     OnRestart on_restart, QWidget* parent = nullptr);

private:
    OnRestart on_restart_;
};

// Click to bind; captures the next key or mouse button (or Esc to cancel).
class KeyCaptureButton : public QPushButton {
    Q_OBJECT

public:
    explicit KeyCaptureButton(QWidget* parent = nullptr);
    void begin_capture();

signals:
    void captured(const QString& name);

protected:
    void keyPressEvent(QKeyEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    void finish(const QString& name);

    bool capturing_ = false;
    bool saw_release_ = true;
};

class KeyCaptureRow : public QWidget {
public:
    KeyCaptureRow(RowContext ctx, const QString& label, const char* key,
                  QWidget* parent = nullptr);
    void refresh();

private:
    RowContext ctx_;
    const char* key_;
    KeyCaptureButton* button_;
    QLabel* label_;
};

// "?" badge beside a module title, full explanation on hover (oracle :1292-1307)
QLabel* info_dot(const QString& text);

// Expandable module card (oracle :1311-1448).
//
// The gear is created once, on the first added row, and connected once - connecting it per
// row made every click toggle as many times as the card had rows.
class ModuleCard : public QFrame {
    Q_OBJECT

public:
    ModuleCard(QWidget* parent, const QString& name, const QString& description,
               const char* enable_key, const RowContext& ctx, QWidget* owner,
               const QString& info = QString());
    QWidget* add_row(QWidget* row);
    void add_rows(std::initializer_list<QWidget*> rows);
    void toggle_expanded();
    void refresh();
    bool has_settings() const { return gear_ != nullptr; }
    QWidget* settings_area() const { return settings_; }
    IconButton* gear_button() const { return gear_; }

protected:
    void leaveEvent(QEvent*) override;

private:
    void ensure_gear();
    void apply_title(bool on);

    const char* enable_key_;
    RowContext ctx_;
    Toggle* toggle_ = nullptr;
    IconButton* gear_ = nullptr;
    QLabel* title_ = nullptr;
    QWidget* settings_ = nullptr;
    QVBoxLayout* rows_layout_ = nullptr;
    QHBoxLayout* head_layout_ = nullptr;
    bool expanded_ = false;
};

class InfoCard : public QFrame {
public:
    InfoCard(const QString& title, const QString& text, QWidget* parent = nullptr);
};

class LinksCard : public QFrame {
public:
    explicit LinksCard(QWidget* parent = nullptr);
};

// swatch grid + hex field, in-app picker (oracle :1499-1546)
class ColorPopup : public QFrame {
    Q_OBJECT

public:
    ColorPopup(const QString& current, QWidget* parent = nullptr);

signals:
    void picked(const QString& colour);

private:
    void choose(const QString& colour);
    void apply_hex();

    QLineEdit* hex_ = nullptr;
};

class ColorRow : public QWidget {
public:
    ColorRow(RowContext ctx, const QString& label, const char* key, QWidget* parent = nullptr);
    void refresh();

private:
    void paint_swatch(const QString& colour);
    void open_popup();

    RowContext ctx_;
    const char* key_;
    QPushButton* swatch_ = nullptr;
};

// Scrollable card column with top/bottom fades, built on demand.
class Page : public QWidget {
public:
    explicit Page(QWidget* parent = nullptr);
    void build(std::function<void(Page&)> builder);
    void add(QWidget* widget);
    QWidget* column() const { return body_; }
    void clear();
    bool built() const { return built_; }

protected:
    void resizeEvent(QResizeEvent*) override;

private:
    void update_fades();

    QWidget* body_ = nullptr;
    QVBoxLayout* column_layout_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    Fade* fade_top_ = nullptr;
    Fade* fade_bottom_ = nullptr;
    bool built_ = false;
};

}  // namespace clarity::gui
