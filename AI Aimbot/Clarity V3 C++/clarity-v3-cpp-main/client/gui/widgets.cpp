#include "gui/widgets.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSvgRenderer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace clarity::gui {
namespace {

QPixmap render_svg(const QString& body, const QColor& colour, int size, qreal dpr = 2.0) {
    QSvgRenderer renderer(body.arg(colour.name()).toUtf8());
    QPixmap pixmap(static_cast<int>(size * dpr), static_cast<int>(size * dpr));
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, pixmap.width(), pixmap.height()));
    pixmap.setDevicePixelRatio(dpr);
    return pixmap;
}

QColor mix(const QColor& a, const QColor& b, qreal t) {
    const qreal w = std::clamp<qreal>(t, 0.0, 1.0);
    return QColor(static_cast<int>(a.red() + (b.red() - a.red()) * w),
                  static_cast<int>(a.green() + (b.green() - a.green()) * w),
                  static_cast<int>(a.blue() + (b.blue() - a.blue()) * w), 255);
}

QLabel* row_label(const QString& text) {
    auto* label = new QLabel(text);
    label->setFixedWidth(140);
    label->setStyleSheet(QString("color:%1; font-size:12px; background:transparent;")
                             .arg(theme::textMuted().name()));
    return label;
}

QString gear_svg() {
    return theme::gearIcon();
}

}  // namespace

// --- Toggle (oracle :691-743) -------------------------------------------------------
Toggle::Toggle(bool checked, QWidget* parent) : QAbstractButton(parent) {
    setCheckable(true);
    setChecked(checked);
    offset_ = checked ? 1.0 : 0.0;
    setFixedSize(theme::kToggleWidth, theme::kToggleHeight);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_Hover);
    connect(this, &QAbstractButton::toggled, this, &Toggle::animate);
}

void Toggle::set_offset(qreal value) {
    offset_ = value;
    update();
}

void Toggle::set_quiet(bool on) {
    setChecked(on);
    offset_ = on ? 1.0 : 0.0;
    update();
}

void Toggle::animate(bool on) {
    auto* animation = new QPropertyAnimation(this, "offset", this);
    animation->setDuration(180);
    animation->setEasingCurve(QEasingCurve::OutCubic);
    animation->setStartValue(offset_);
    animation->setEndValue(on ? 1.0 : 0.0);
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void Toggle::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);

    const qreal radius = height() / 2.0;
    p.setBrush(mix(theme::trackOff(), theme::accent(), offset_));
    p.drawRoundedRect(rect(), radius, radius);

    const int knob = theme::kToggleKnob;
    const int travel = width() - 6 - knob;
    const int x = 3 + static_cast<int>(std::lround(travel * offset_));
    p.setBrush(mix(theme::knobOff(), theme::knobOn(), offset_));
    p.drawEllipse(QRect(x, 3, knob, knob));
}

// --- PillButton (oracle :840-860) ---------------------------------------------------
PillButton::PillButton(const QString& text, int width, int height, bool accent, QWidget* parent)
    : QPushButton(text, parent) {
    if (width > 0) setFixedWidth(width);
    setFixedHeight(height);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setStyleSheet(QString("QPushButton { border:none; border-radius:%1px; font-size:11.5px; "
                          "font-weight:600; color:%2; background:%3; }"
                          "QPushButton:hover { background:%4; }")
                      .arg(height / 2)
                      .arg(accent ? theme::onAccent().name() : theme::text().name())
                      .arg(accent ? theme::accent().name() : theme::card().name())
                      .arg(accent ? theme::accentHover().name() : theme::cardHover().name()));
}

// --- IconButton (oracle :805-838) ---------------------------------------------------
IconButton::IconButton(const QString& svg_body, int icon_size, int box, QWidget* parent)
    : QPushButton(parent), svg_(svg_body), icon_size_(icon_size) {
    setFixedSize(box, box);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_Hover);
    apply();
}

void IconButton::set_active(bool on) {
    active_ = on;
    apply();
}

void IconButton::enterEvent(QEnterEvent*) {
    hovered_ = true;
    apply();
}

void IconButton::leaveEvent(QEvent*) {
    hovered_ = false;
    apply();
}

void IconButton::apply() {
    const QColor fg = (hovered_ || active_) ? theme::gearHover() : theme::gearIdle();
    const QString hover = hovered_ ? theme::hoverOverlay().name(QColor::HexArgb)
                                   : QStringLiteral("transparent");
    setIcon(QIcon(render_svg(svg_, fg, icon_size_)));
    setIconSize(QSize(icon_size_, icon_size_));
    setStyleSheet(QString("QPushButton { border:none; background:%1; border-radius:8px; }")
                      .arg(hover));
}

// --- Fade (oracle :861-884) ---------------------------------------------------------
Fade::Fade(const QColor& colour, bool bottom, QWidget* parent)
    : QWidget(parent), colour_(colour), bottom_(bottom) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
}

void Fade::paintEvent(QPaintEvent*) {
    QPainter p(this);
    QLinearGradient gradient(0, 0, 0, height());
    QColor solid = colour_;
    solid.setAlpha(255);
    QColor clear = colour_;
    clear.setAlpha(0);
    if (bottom_) {
        gradient.setColorAt(0.0, clear);
        gradient.setColorAt(1.0, solid);
    } else {
        gradient.setColorAt(0.0, solid);
        gradient.setColorAt(1.0, clear);
    }
    p.fillRect(rect(), gradient);
}

// --- SliderRow (oracle :886-965) ----------------------------------------------------
SliderRow::SliderRow(RowContext ctx, const QString& label, const char* key, double lo, double hi,
                     double step, const QString& format, bool integer, int cap_override,
                     QWidget* parent)
    : QWidget(parent),
      ctx_(std::move(ctx)),
      label_(label),
      key_(key),
      lo_(lo),
      step_(step),
      integer_(integer),
      format_(format) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto* label_widget = row_label(label);
    layout->addWidget(label_widget);

    // sliders are integer-valued; the real range is mapped through step
    const int steps = static_cast<int>(std::lround((hi - lo) / step));
    slider_ = new QSlider(Qt::Horizontal);
    slider_->setRange(0, std::max(0, steps));
    slider_->setFixedHeight(18);
    slider_->setCursor(Qt::PointingHandCursor);
    slider_->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(slider_, 1);

    value_ = new QLabel;
    value_->setFixedWidth(52);
    value_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    value_->setStyleSheet(
        QString("color:%1; font-size:11.5px; background:transparent;").arg(theme::text().name()));
    layout->addWidget(value_);

    connect(slider_, &QSlider::valueChanged, this, [this](int raw) {
        const double real = to_real(raw);
        value_->setText(format_.arg(integer_ ? static_cast<int>(real) : real));
        ctx_.set(key_, integer_ ? nlohmann::json(static_cast<int>(real))
                                : nlohmann::json(real));
    });

    (void)cap_override;
}

double SliderRow::to_real(int raw) const { return lo_ + raw * step_; }

void SliderRow::refresh() {
    const core::Config cfg = ctx_.get();
    const nlohmann::json value = cfg.field(key_);
    const double real = value.is_number() ? value.get<double>() : lo_;
    const int raw = static_cast<int>(std::lround((real - lo_) / step_));
    slider_->blockSignals(true);
    slider_->setValue(std::clamp(raw, slider_->minimum(), slider_->maximum()));
    slider_->blockSignals(false);
    value_->setText(format_.arg(integer_ ? static_cast<int>(real) : real));
}

// --- ComboRow (oracle :1050-1086) ---------------------------------------------------
ComboRow::ComboRow(RowContext ctx, const QString& label, const char* key,
                   const QStringList& items, QWidget* parent)
    : QWidget(parent), ctx_(std::move(ctx)), label_(label), key_(key) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    label_widget_ = row_label(label);
    layout->addWidget(label_widget_);

    combo_ = new QComboBox;
    combo_->addItems(items);
    combo_->setFixedHeight(24);
    combo_->setCursor(Qt::PointingHandCursor);
    combo_->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(combo_, 1);
    connect(combo_, &QComboBox::currentTextChanged, this, &ComboRow::changed);
}

void ComboRow::changed(const QString& text) { ctx_.set(key_, text.toStdString()); }

void ComboRow::refresh() {
    const core::Config cfg = ctx_.get();
    const nlohmann::json value = cfg.field(key_);
    combo_->blockSignals(true);
    if (value.is_string()) combo_->setCurrentText(QString::fromStdString(value.get<std::string>()));
    combo_->blockSignals(false);
}

RestartComboRow::RestartComboRow(RowContext ctx, const QString& label, const char* key,
                                 const QStringList& items, OnRestart on_restart, QWidget* parent)
    : ComboRow(std::move(ctx), label, key, items, parent), on_restart_(std::move(on_restart)) {}

void RestartComboRow::changed(const QString& text) {
    ComboRow::changed(text);
    if (on_restart_) on_restart_();
}

// --- EditRow (oracle :1099-1137) ----------------------------------------------------
EditRow::EditRow(RowContext ctx, const QString& label, const char* key, bool numeric,
                 QWidget* parent)
    : QWidget(parent), ctx_(std::move(ctx)), key_(key) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    layout->addWidget(row_label(label));

    edit_ = new QLineEdit;
    edit_->setFixedHeight(24);
    if (numeric) edit_->setValidator(new QIntValidator(1, 65535, edit_));
    layout->addWidget(edit_, 1);

    connect(edit_, &QLineEdit::textEdited, this, [this](const QString& text) {
        ctx_.set(key_, text.toStdString());
    });
}

void EditRow::refresh() {
    const core::Config cfg = ctx_.get();
    const nlohmann::json value = cfg.field(key_);
    if (value.is_string()) {
        edit_->setText(QString::fromStdString(value.get<std::string>()));
    } else if (value.is_number_integer()) {
        edit_->setText(QString::number(value.get<long long>()));
    }
}

// --- ToggleRow (oracle :1139-1159) --------------------------------------------------
ToggleRow::ToggleRow(RowContext ctx, const QString& label, const char* key, QWidget* parent)
    : QWidget(parent), ctx_(std::move(ctx)), key_(key) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    label_ = row_label(label);
    layout->addWidget(label_, 1);

    toggle_ = new Toggle(false);
    layout->addWidget(toggle_);
    connect(toggle_, &QAbstractButton::toggled, this, [this](bool on) { ctx_.set(key_, on); });
}

void ToggleRow::refresh() {
    const core::Config cfg = ctx_.get();
    const nlohmann::json value = cfg.field(key_);
    toggle_->set_quiet(value.is_boolean() && value.get<bool>());
}

RestartToggleRow::RestartToggleRow(RowContext ctx, const QString& label, const char* key,
                                   OnRestart on_restart, QWidget* parent)
    : ToggleRow(std::move(ctx), label, key, parent), on_restart_(std::move(on_restart)) {
    connect(toggle_, &QAbstractButton::toggled, this, [this](bool) {
        if (on_restart_) on_restart_();
    });
}

// --- KeyCaptureButton (oracle :1194-1256) -------------------------------------------
KeyCaptureButton::KeyCaptureButton(QWidget* parent) : QPushButton(parent) {
    setFixedHeight(24);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setText("bind");
    connect(this, &QPushButton::clicked, this, &KeyCaptureButton::begin_capture);
}

void KeyCaptureButton::begin_capture() {
    capturing_ = true;
    saw_release_ = false;
    setText("press a key...");
    setFocus();
}

void KeyCaptureButton::finish(const QString& name) {
    capturing_ = false;
    setText(name.isEmpty() ? QStringLiteral("bind") : name);
    if (!name.isEmpty()) emit captured(name);
}

void KeyCaptureButton::keyPressEvent(QKeyEvent* e) {
    if (!capturing_) {
        QPushButton::keyPressEvent(e);
        return;
    }
    if (e->key() == Qt::Key_Escape) {
        finish(QString());
        return;
    }
    const QString text = e->text().trimmed().toLower();
    if (!text.isEmpty() && text.at(0).isPrint()) {
        finish(text);
        return;
    }
    finish(QKeySequence(e->key()).toString().toLower());
}

void KeyCaptureButton::mousePressEvent(QMouseEvent* e) {
    if (!capturing_) {
        QPushButton::mousePressEvent(e);
        return;
    }
    saw_release_ = false;
    switch (e->button()) {
        case Qt::LeftButton: finish("left"); break;
        case Qt::RightButton: finish("right"); break;
        case Qt::MiddleButton: finish("middle"); break;
        default: break;
    }
}

void KeyCaptureButton::mouseReleaseEvent(QMouseEvent* e) {
    saw_release_ = true;
    QPushButton::mouseReleaseEvent(e);
}

KeyCaptureRow::KeyCaptureRow(RowContext ctx, const QString& label, const char* key,
                             QWidget* parent)
    : QWidget(parent), ctx_(std::move(ctx)), key_(key) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    label_ = row_label(label);
    layout->addWidget(label_, 1);

    button_ = new KeyCaptureButton;
    layout->addWidget(button_);
    connect(button_, &KeyCaptureButton::captured, this,
            [this](const QString& name) { ctx_.set(key_, name.toStdString()); });
}

void KeyCaptureRow::refresh() {
    const core::Config cfg = ctx_.get();
    const nlohmann::json value = cfg.field(key_);
    button_->setText(value.is_string()
                         ? QString::fromStdString(value.get<std::string>())
                         : QStringLiteral("bind"));
}

// --- info dot (oracle :1292-1307) ---------------------------------------------------
QLabel* info_dot(const QString& text) {
    auto* dot = new QLabel("?");
    dot->setFixedSize(16, 16);
    dot->setAlignment(Qt::AlignCenter);
    dot->setStyleSheet(QString("QLabel { background:%1; color:%2; border:1px solid #3A3A42;"
                              " border-radius:8px; font-size:11px; font-weight:700; }")
                           .arg(theme::card().name(), theme::textMuted().name()));
    dot->setCursor(Qt::PointingHandCursor);
    QString wrapped = text;
    dot->setToolTip(wrapped);
    return dot;
}

// --- ModuleCard (oracle :1311-1448) -------------------------------------------------
ModuleCard::ModuleCard(QWidget* parent, const QString& name, const QString& description,
                       const char* enable_key, const RowContext& ctx, QWidget* owner,
                       const QString& info)
    : QFrame(parent), enable_key_(enable_key), ctx_(ctx) {
    Q_UNUSED(owner);
    setObjectName("card");
    setAttribute(Qt::WA_Hover);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto* head = new QWidget;
    head->setStyleSheet("background: transparent;");
    head_layout_ = new QHBoxLayout(head);
    head_layout_->setContentsMargins(18, 12, 16, 12);
    head_layout_->setSpacing(12);

    auto* column = new QVBoxLayout;
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(3);
    auto* title_row = new QHBoxLayout;
    title_row->setContentsMargins(0, 0, 0, 0);
    title_row->setSpacing(6);
    title_ = new QLabel(name);
    title_row->addWidget(title_);
    if (!info.isEmpty()) title_row->addWidget(info_dot(info));
    title_row->addStretch(1);
    column->addLayout(title_row);

    auto* desc = new QLabel(description);
    desc->setStyleSheet(
        QString("color:%1; font-size:11.5px; background:transparent;").arg(theme::textMuted().name()));
    column->addWidget(desc);
    head_layout_->addLayout(column);
    head_layout_->addStretch(1);
    outer->addWidget(head);

    settings_ = new QWidget;
    settings_->setStyleSheet("background: transparent;");
    settings_->setVisible(false);
    settings_->setMaximumHeight(0);
    rows_layout_ = new QVBoxLayout(settings_);
    rows_layout_->setContentsMargins(18, 0, 16, 14);
    rows_layout_->setSpacing(8);
    auto* line = new QFrame;
    line->setFixedHeight(1);
    line->setStyleSheet(QString("background:%1;").arg(theme::divider().name()));
    rows_layout_->addWidget(line);
    rows_layout_->addSpacing(2);
    outer->addWidget(settings_);

    if (enable_key_ != nullptr) {
        toggle_ = new Toggle(false);
        toggle_->setChecked(ctx_.get().field(enable_key_).is_boolean() &&
                            ctx_.get().field(enable_key_).get<bool>());
        toggle_->set_quiet(toggle_->isChecked());
        head_layout_->addWidget(toggle_);
        apply_title(true);
        connect(toggle_, &QAbstractButton::toggled, this, [this](bool on) {
            ctx_.set(enable_key_, on);
            apply_title(on);
        });
    }
}

void ModuleCard::apply_title(bool) {
    // the switch carries the state; the title colour never changes (oracle :1420-1423)
    title_->setStyleSheet(
        QString("color:%1; font-size:14px; font-weight:600; background:transparent;")
            .arg(theme::text().name()));
}

void ModuleCard::ensure_gear() {
    if (gear_ != nullptr) return;
    gear_ = new IconButton(theme::gearIcon());
    connect(gear_, &QPushButton::clicked, this, &ModuleCard::toggle_expanded);
    const int insert_at = head_layout_->count() - (toggle_ != nullptr ? 1 : 0);
    head_layout_->insertWidget(insert_at, gear_);
}

QWidget* ModuleCard::add_row(QWidget* row) {
    ensure_gear();
    rows_layout_->addWidget(row);
    return row;
}

void ModuleCard::add_rows(std::initializer_list<QWidget*> rows) {
    for (QWidget* row : rows) add_row(row);
}

void ModuleCard::toggle_expanded() {
    expanded_ = !expanded_;
    if (gear_) gear_->set_active(expanded_);

    const int target = expanded_ ? settings_->sizeHint().height() : 0;
    auto* animation = new QPropertyAnimation(settings_, "maximumHeight", this);
    animation->setDuration(170);
    animation->setEasingCurve(QEasingCurve::OutCubic);
    if (expanded_) {
        settings_->setVisible(true);
        animation->setStartValue(settings_->height());
        animation->setEndValue(target);
        connect(animation, &QPropertyAnimation::finished, this,
                [this] { settings_->setMaximumHeight(16777215); });
    } else {
        settings_->setMaximumHeight(settings_->height());
        animation->setStartValue(settings_->height());
        animation->setEndValue(0);
        connect(animation, &QPropertyAnimation::finished, this,
                [this] { settings_->setVisible(false); });
    }
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void ModuleCard::refresh() {
    if (enable_key_ == nullptr) return;
    const bool on = ctx_.get().field(enable_key_).is_boolean() &&
                    ctx_.get().field(enable_key_).get<bool>();
    if (toggle_) toggle_->set_quiet(on);
    apply_title(on);
}

void ModuleCard::leaveEvent(QEvent* e) {
    // a stale hover on the card leaves the gear lit after the pointer is gone
    if (gear_) gear_->set_active(false);
    QFrame::leaveEvent(e);
}

// --- InfoCard (oracle :1450-1468) ---------------------------------------------------
InfoCard::InfoCard(const QString& title, const QString& text, QWidget* parent) : QFrame(parent) {
    setObjectName("card");
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 11, 16, 11);
    layout->setSpacing(2);
    auto* heading = new QLabel(title);
    heading->setStyleSheet(
        QString("color:%1; font-size:12.5px; font-weight:600; background:transparent;")
            .arg(theme::textMuted().name()));
    layout->addWidget(heading);
    auto* body = new QLabel(text);
    body->setWordWrap(true);
    body->setStyleSheet(
        QString("color:%1; font-size:11.5px; background:transparent;").arg(theme::textMuted().name()));
    layout->addWidget(body);
}

// --- LinksCard (oracle :1470-1497) --------------------------------------------------
LinksCard::LinksCard(QWidget* parent) : QFrame(parent) {
    setObjectName("card");
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 11, 16, 11);
    layout->setSpacing(2);
    auto* title = new QLabel("clarity v3");
    title->setStyleSheet(
        QString("color:%1; font-size:12.5px; font-weight:600; background:transparent;")
            .arg(theme::textMuted().name()));
    layout->addWidget(title);
    auto* links = new QLabel(QString("<a href=\"https://discord.gg/claritymoe\" style=\"color:%1;\">"
                                     "discord.gg/claritymoe</a>"
                                     "<span style=\"color:%2;\"> &nbsp;&middot;&nbsp; </span>"
                                     "<a href=\"https://clarity.moe\" style=\"color:%1;\">"
                                     "clarity.moe</a>")
                                 .arg(theme::accent().name(), theme::textMuted().name()));
    links->setOpenExternalLinks(true);
    links->setTextFormat(Qt::RichText);
    links->setStyleSheet("font-size:11.5px; background:transparent;");
    layout->addWidget(links);
}

// --- ColorPopup / ColorRow (oracle :1499-1603) --------------------------------------
namespace {
const char* kSwatches[] = {"#6B00E8", "#FF4D4D", "#FF8A3D", "#FFC53D", "#4ADE80", "#2DD4BF",
                           "#38BDF8", "#818CF8", "#C084FC", "#F9FAFB", "#9CA3AF", "#111417"};
}  // namespace

ColorPopup::ColorPopup(const QString& current, QWidget* parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint) {
    setAttribute(Qt::WA_TranslucentBackground);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    auto* box = new QFrame;
    box->setStyleSheet("QFrame { background: #161618; border: 1px solid "
                       "rgba(255,255,255,0.10); border-radius: 12px; }");
    root->addWidget(box);
    auto* inner = new QVBoxLayout(box);
    inner->setContentsMargins(14, 12, 14, 12);
    inner->setSpacing(10);

    auto* grid = new QGridLayout;
    grid->setSpacing(8);
    for (int i = 0; i < 12; ++i) {
        const QString hex = QString::fromLatin1(kSwatches[i]);
        auto* button = new QPushButton;
        button->setFixedSize(24, 24);
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::NoFocus);
        const QString border = hex.compare(current, Qt::CaseInsensitive) == 0
                                   ? QStringLiteral("2px solid #ECECEF")
                                   : QStringLiteral("1px solid rgba(255,255,255,0.14)");
        button->setStyleSheet(
            QString("background:%1; border:%2; border-radius:7px;").arg(hex, border));
        connect(button, &QPushButton::clicked, this, [this, hex] { choose(hex); });
        grid->addWidget(button, i / 6, i % 6, Qt::AlignLeft);
    }
    inner->addLayout(grid);

    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    hex_ = new QLineEdit(current);
    hex_->setFixedHeight(28);
    row->addWidget(hex_, 1);
    auto* apply_button = new PillButton("Apply", 56, 24);
    row->addWidget(apply_button);
    inner->addLayout(row);
    connect(apply_button, &QPushButton::clicked, this, &ColorPopup::apply_hex);
    connect(hex_, &QLineEdit::returnPressed, this, &ColorPopup::apply_hex);
}

void ColorPopup::choose(const QString& colour) {
    emit picked(colour);
    close();
}

void ColorPopup::apply_hex() {
    const QColor colour(hex_->text().trimmed());
    if (colour.isValid()) {
        choose(colour.name());
    } else {
        hex_->selectAll();
        hex_->setFocus();
    }
}

ColorRow::ColorRow(RowContext ctx, const QString& label, const char* key, QWidget* parent)
    : QWidget(parent), ctx_(std::move(ctx)), key_(key) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto* name = new QLabel(label);
    name->setFixedWidth(140);
    name->setStyleSheet(
        QString("color:%1; font-size:12px; background:transparent;").arg(theme::textMuted().name()));
    layout->addWidget(name);
    layout->addStretch(1);

    swatch_ = new QPushButton;
    swatch_->setFixedSize(46, 22);
    swatch_->setCursor(Qt::PointingHandCursor);
    swatch_->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(swatch_);
    connect(swatch_, &QPushButton::clicked, this, &ColorRow::open_popup);
    refresh();
}

void ColorRow::paint_swatch(const QString& colour) {
    swatch_->setStyleSheet(
        QString("background:%1; border:1px solid rgba(255,255,255,0.15); border-radius:8px;")
            .arg(colour));
}

void ColorRow::open_popup() {
    const nlohmann::json value = ctx_.get().field(key_);
    const QString current =
        value.is_string() ? QString::fromStdString(value.get<std::string>()) : QString();
    auto* popup = new ColorPopup(current, this);
    connect(popup, &ColorPopup::picked, this, [this](const QString& colour) {
        ctx_.set(key_, colour.toStdString());
        paint_swatch(colour);
    });
    popup->move(swatch_->mapToGlobal(QPoint(swatch_->width() - 190, swatch_->height() + 6)));
    popup->show();
}

void ColorRow::refresh() {
    const nlohmann::json value = ctx_.get().field(key_);
    paint_swatch(value.is_string() ? QString::fromStdString(value.get<std::string>())
                                   : QStringLiteral("#6B00E8"));
}

// --- Page ---------------------------------------------------------------------------
Page::Page(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    scroll_ = new QScrollArea;
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setStyleSheet("QScrollArea { border:none; background:transparent; }");

    body_ = new QWidget;
    body_->setObjectName("body");
    column_layout_ = new QVBoxLayout(body_);
    column_layout_->setContentsMargins(16, 4, 16, 28);
    column_layout_->setSpacing(11);
    scroll_->setWidget(body_);
    layout->addWidget(scroll_, 1);

    fade_top_ = new Fade(theme::windowBg(), false, this);
    fade_bottom_ = new Fade(theme::windowBg(), true, this);
    fade_top_->raise();
    fade_bottom_->raise();

    connect(scroll_->verticalScrollBar(), &QScrollBar::valueChanged, this,
            [this] { update_fades(); });
}

void Page::build(std::function<void(Page&)> builder) {
    if (built_) return;
    built_ = true;
    builder(*this);
    column_layout_->addStretch(1);
    update_fades();
}

void Page::add(QWidget* widget) { column_layout_->addWidget(widget); }

void Page::clear() {
    while (column_layout_->count() > 0) {
        QLayoutItem* item = column_layout_->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    built_ = false;
}

void Page::resizeEvent(QResizeEvent* e) {
    fade_top_->setGeometry(0, 0, width(), 18);
    fade_bottom_->setGeometry(0, height() - theme::kFadeHeight, width(), theme::kFadeHeight);
    update_fades();
    QWidget::resizeEvent(e);
}

void Page::update_fades() {
    QScrollBar* bar = scroll_->verticalScrollBar();
    fade_top_->setVisible(bar->value() > 2);
    fade_bottom_->setVisible(bar->value() < bar->maximum() - 2);
}

}  // namespace clarity::gui
