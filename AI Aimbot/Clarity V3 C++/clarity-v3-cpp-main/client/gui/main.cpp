// Qt6 menu (oracle main_newgui.py:2015-2114).
//
// C5 slice 2: the widget set is wired in and the Aim page is complete. The other five pages
// carry their primary card and are filled in the following slices; `--selftest` grows with
// them.

#include "core/config.h"
#include "gui/theme.h"
#include "gui/widgets.h"

#include <QApplication>
#include <QButtonGroup>
#include <QDir>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QStackedWidget>
#include <QThread>
#include <QSvgRenderer>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <windows.h>

#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace clarity;
using namespace clarity::gui;

const char* kNavLabels[] = {"Aim", "Input", "Visuals", "Misc", "Configs", "Settings"};

QPixmap tinted(const QString& svg, const QColor& colour, int size, qreal dpr = 2.0) {
    QSvgRenderer renderer(svg.arg(colour.name()).toUtf8());
    QPixmap pixmap(static_cast<int>(size * dpr), static_cast<int>(size * dpr));
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, pixmap.width(), pixmap.height()));
    pixmap.setDevicePixelRatio(dpr);
    return pixmap;
}

// oracle NavItem (main_newgui.py:745-803)
class NavItem : public QAbstractButton {
public:
    explicit NavItem(int index, QWidget* parent = nullptr)
        : QAbstractButton(parent), index_(index) {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(theme::kNavHeight);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setText(QString::fromLatin1(kNavLabels[index]));
    }

    void setChecked(bool on) {
        QAbstractButton::setChecked(on);
        update();
    }

protected:
    void enterEvent(QEnterEvent*) override {
        hovered_ = true;
        update();
    }
    void leaveEvent(QEvent*) override {
        hovered_ = false;
        update();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool on = isChecked();
        const QColor fill = on ? (hovered_ ? theme::accentHover() : theme::accent())
                               : (hovered_ ? theme::hoverOverlay() : QColor(0, 0, 0, 0));
        const QColor fg =
            on ? theme::onAccent() : (hovered_ ? theme::iconHover() : theme::iconIdle());

        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(rect(), theme::kNavRadius, theme::kNavRadius);
        p.drawPixmap(16, (height() - 19) / 2, tinted(theme::iconName(index_), fg, 19));

        QFont f(theme::fontFamily());
        f.setPixelSize(13);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(fg);
        p.drawText(QRect(46, 0, width() - 52, height()), Qt::AlignVCenter | Qt::AlignLeft,
                   text());
    }

private:
    int index_;
    bool hovered_ = false;
};

class ClientWindow : public QWidget {
public:
    explicit ClientWindow(core::ConfigManager& cfg) : cfg_(cfg) {
        context_.get = [this] { return cfg_.snapshot(); };
        context_.set = [this](const char* key, nlohmann::json value) {
            pending_[key] = std::move(value);
            save_timer_.start();
        };

        setWindowFlags(Qt::FramelessWindowHint | Qt::Window);
        setAttribute(Qt::WA_TranslucentBackground);
        setWindowTitle("Clarity");
        resize(theme::kPanelWidth + 2 * theme::kMargin,
               theme::kPanelHeight + 2 * theme::kMargin);

        save_timer_.setSingleShot(true);
        save_timer_.setInterval(300);
        connect(&save_timer_, &QTimer::timeout, this, &ClientWindow::flush);

        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(theme::kMargin, theme::kMargin, theme::kMargin,
                                  theme::kMargin);
        auto* panel = new QFrame;
        panel->setObjectName("panel");
        outer->addWidget(panel);

        auto* shadow = new QGraphicsDropShadowEffect(panel);
        shadow->setBlurRadius(48);
        shadow->setOffset(0, 16);
        shadow->setColor(QColor(0, 0, 0, 150));
        panel->setGraphicsEffect(shadow);

        auto* row = new QHBoxLayout(panel);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(0);

        auto* sidebar = new QFrame;
        sidebar->setObjectName("sidebar");
        sidebar->setFixedWidth(theme::kSidebarWidth);
        auto* side = new QVBoxLayout(sidebar);
        side->setContentsMargins(12, 16, 12, 12);
        side->setSpacing(6);

        group_ = new QButtonGroup(this);
        group_->setExclusive(true);
        for (int i = 0; i < 6; ++i) {
            auto* item = new NavItem(i);
            group_->addButton(item, i);
            side->addWidget(item);
            navs_.push_back(item);
        }
        side->addStretch(1);
        row->addWidget(sidebar);

        auto* divider = new QFrame;
        divider->setObjectName("divider");
        divider->setFixedWidth(1);
        row->addWidget(divider);

        auto* right = new QWidget;
        auto* right_layout = new QVBoxLayout(right);
        right_layout->setContentsMargins(0, 0, 0, 0);
        right_layout->setSpacing(0);

        auto* top = new QWidget;
        top->setObjectName("topbar");
        top->setFixedHeight(theme::kTopBarHeight);
        auto* top_layout = new QHBoxLayout(top);
        top_layout->setContentsMargins(0, 0, 20, 0);
        top_layout->addStretch(1);
        auto* close_button = new QPushButton(QString::fromUtf8("\xE2\x9C\x95"));
        close_button->setObjectName("closeBtn");
        close_button->setFixedSize(26, 26);
        close_button->setCursor(Qt::PointingHandCursor);
        close_button->setFocusPolicy(Qt::NoFocus);
        connect(close_button, &QPushButton::clicked, this, &QWidget::close);
        top_layout->addWidget(close_button);
        auto* brand = new QLabel("clarity");
        brand->setObjectName("brand");
        top_layout->addWidget(brand);
        right_layout->addWidget(top);

        stack_ = new QStackedWidget;
        for (int i = 0; i < 6; ++i) {
            auto* page = new Page;
            pages_.push_back(page);
            stack_->addWidget(page);
        }
        right_layout->addWidget(stack_, 1);
        row->addWidget(right, 1);

        navs_[0]->setChecked(true);
        connect(group_, &QButtonGroup::idClicked, this, [this](int id) { show_page(id); });
        show_page(0);
    }

    void show_page(int index) {
        stack_->setCurrentIndex(index);
        Page* page = pages_[static_cast<std::size_t>(index)];
        if (index == 0) {
            page->build([this](Page& p) { build_aim(p); });
        } else if (index == 1) {
            page->build([this](Page& p) { build_input(p); });
        } else if (index == 2) {
            page->build([this](Page& p) { build_visuals(p); });
        } else if (index == 3) {
            page->build([this](Page& p) { build_misc(p); });
        } else if (index == 4) {
            page->build([this](Page& p) { build_configs(p); });
        } else {
            page->build([this](Page& p) { build_settings(p); });
        }
    }

    void enable_acrylic() {
        struct CompositionAttribData {
            int attribute;
            void* data;
            SIZE_T size;
        };
        struct AccentPolicy {
            int state;
            int flags;
            int gradient_colour;
            int animation_id;
        };
        AccentPolicy policy{4, 2, 0x20101012, 0};
        CompositionAttribData attrib{19, &policy, sizeof(policy)};

        using Fn = BOOL(WINAPI*)(HWND, void*);
        if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
            auto fn = reinterpret_cast<Fn>(GetProcAddress(user32, "SetWindowCompositionAttribute"));
            if (fn) fn(reinterpret_cast<HWND>(winId()), &attrib);
        }
    }

    QStackedWidget* stack() const { return stack_; }

    // selftest accessors
    ModuleCard* first_card() const {
        for (Page* page : pages_) {
            if (!page->built()) continue;
            const auto cards = page->column()->findChildren<ModuleCard*>();
            if (!cards.isEmpty()) return cards.first();
        }
        return nullptr;
    }

    // bring every row back in line with the config (preset load)
    void refresh_all() {
        for (auto& [widget, refresh] : binders_) {
            if (widget != nullptr && refresh) refresh();
        }
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF panel(theme::kMargin, theme::kMargin, theme::kPanelWidth,
                           theme::kPanelHeight);
        QPainterPath path;
        path.addRoundedRect(panel, theme::kRadius, theme::kRadius);
        p.fillPath(path, theme::windowBg());
        p.setPen(QPen(theme::windowBorder(), 1.0));
        p.drawPath(path);
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton &&
            e->position().y() < theme::kMargin + theme::kTopBarHeight) {
            drag_ = e->globalPosition().toPoint() - frameGeometry().topLeft();
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (drag_ && (e->buttons() & Qt::LeftButton)) move(e->globalPosition().toPoint() - *drag_);
    }
    void mouseReleaseEvent(QMouseEvent*) override { drag_.reset(); }
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Escape) close();
        QWidget::keyPressEvent(e);
    }

private:
    void flush() {
        if (pending_.empty()) return;
        cfg_.apply(nlohmann::json(pending_));
        pending_.clear();
        cfg_.save();
    }

    // --- pages -----------------------------------------------------------------
    void build_aim(Page& page) {
        auto* aim = new ModuleCard(this, "Aim Assist", "Aims at players for you", "aim_enabled",
                                  context_, this);
        aim->add_rows({
            new KeyCaptureRow(context_, "Aim Hotkey", "aim_hotkey"),
            new ComboRow(context_, "Aim Bone", "aim_bone", {"head", "neck", "torso", "custom"}),
            new SliderRow(context_, "Custom Offset", "custom_offset", 0.0, 1.0, 0.01, "{:.2f}",
                          false),
            new SliderRow(context_, "Regular FOV", "regular_fov", 10, 300, 5, "{:d}", true),
            new SliderRow(context_, "ADS FOV", "ads_fov", 10, 300, 5, "{:d}", true),
            new SliderRow(context_, "Regular Strength", "regular_strength", 0.01, 1.0, 0.01,
                          "{:.2f}", false),
            new SliderRow(context_, "ADS Strength", "ads_strength", 0.01, 1.0, 0.01, "{:.2f}",
                          false),
            new SliderRow(context_, "Smoothing", "smoothing", 1, 100, 1, "{:d}", true),
        });
        page.add(aim);

        auto* trigger = new ModuleCard(this, "Triggerbot", "Fires when your crosshair is on a target",
                                       "trigger_enabled", context_, this);
        trigger->add_rows({
            new KeyCaptureRow(context_, "Trigger Hotkey", "trigger_hotkey"),
            new SliderRow(context_, "Delay (ms)", "trigger_settle_ms", 0, 500, 5, "{:d}", true),
        });
        page.add(trigger);

        auto* circle = new ModuleCard(this, "FOV Circle", "Aim radius drawn at screen center",
                                      "draw_fov", context_, this);
        circle->add_rows({new ToggleRow(context_, "Draw Outlines", "fov_outlines")});
        page.add(circle);
    }

    void build_input(Page& page) {
        auto* card = new ModuleCard(this, "Input Backend", "How mouse movement is delivered",
                                    nullptr, context_, this);
        card->add_rows({
            new RestartComboRow(context_, "Backend", "input_backend",
                                {"sendinput", "ds4_rewasd", "clarityaim", "makcu", "arduino",
                                 "rp2040"},
                                [] {}),
        });
        page.add(card);
    }

    void build_visuals(Page& page) {
        auto* viewer = new ModuleCard(this, "Neural Network Viewer",
                                      "Live AI feed in a separate window", "overlay_enabled",
                                      context_, this);
        viewer->add_rows(
            {new SliderRow(context_, "Viewer FPS", "overlay_fps", 15, 144, 1, "{:d}", true)});
        page.add(viewer);
    }

    void build_misc(Page& page) {
        auto* capture = new ModuleCard(this, "Capture", "Capture settings, size follows the model",
                                       nullptr, context_, this);
        capture->add_rows({
            new SliderRow(context_, "Inference FPS", "capture_fps", 30, 240, 5, "{:d}", true),
            new RestartComboRow(context_, "Backend", "capture_backend", {"mss", "bettercam"},
                                [] {}),
        });
        page.add(capture);
    }

    void build_configs(Page& page) {
        page.add(new InfoCard("Configs", "Preset load / save lands in the next slice."));
    }

    void build_settings(Page& page) {
        auto* menu = new ModuleCard(this, "Menu", "Show / hide this window", nullptr, context_,
                                    this);
        menu->add_rows({new KeyCaptureRow(context_, "Menu Key", "menu_key")});
        page.add(menu);
        page.add(new InfoCard("Log", "Runtime output renders here in the next slice."));
    }

    core::ConfigManager& cfg_;
    RowContext context_;
    nlohmann::json pending_ = nlohmann::json::object();
    QTimer save_timer_;
    QButtonGroup* group_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    std::vector<NavItem*> navs_;
    std::vector<Page*> pages_;
    std::vector<std::pair<QWidget*, std::function<void()>>> binders_;
    std::optional<QPoint> drag_;
};

// Render assertions so a broken layout fails a command rather than needing eyes on a PNG.
int selftest(ClientWindow& window) {
    window.resize(theme::kPanelWidth + 2 * theme::kMargin,
                  theme::kPanelHeight + 2 * theme::kMargin);
    window.show();
    QApplication::processEvents();
    QApplication::processEvents();

    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failures;
    };

    QImage image(window.size(), QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    window.render(&image);

    const int mid_x = theme::kMargin + theme::kPanelWidth / 2;
    const int mid_y = theme::kMargin + theme::kPanelHeight / 2;
    const QColor centre = image.pixelColor(mid_x, mid_y);
    expect(centre.alpha() > 200, "panel is painted");
    expect(centre.red() < 60 && centre.blue() < 60, "panel is dark");
    expect(image.pixelColor(2, 2).alpha() < 40, "outer margin is transparent");

    const int nav_x = theme::kMargin + 20;
    const int first_y = theme::kMargin + 16 + theme::kNavRadius;
    const QColor active = image.pixelColor(nav_x, first_y);
    expect(active.red() > 200 && active.green() < 130, "active nav pill is accent");

    // a card must exist on the Aim page and be lighter than the panel
    QStackedWidget* stack = window.stack();
    expect(stack != nullptr, "page stack exists");
    bool card_found = false;
    for (int x = theme::kMargin + theme::kSidebarWidth + 40;
         x < theme::kMargin + theme::kPanelWidth - 40 && !card_found; ++x) {
        for (int y = theme::kMargin + theme::kTopBarHeight + 20;
             y < theme::kMargin + 220; ++y) {
            const QColor c = image.pixelColor(x, y);
            if (c.alpha() > 200 && c.red() > 0x18 && c.red() < 0x28) card_found = true;
        }
    }
    expect(card_found, "module card is rendered");

    // switching pages must swap content
    if (stack != nullptr) {
        const QWidget* before = stack->currentWidget();
        window.show_page(5);
        QApplication::processEvents();
        expect(stack->currentWidget() != before, "nav switches pages");
    }

    // one gear click expands exactly once (the old code connected the gear per added row, so
    // a card with 8 rows toggled 8 times and snapped shut again)
    {
        window.show_page(0);            // the card must be on a visible page to have height
        for (int i = 0; i < 10; ++i) QApplication::processEvents();
        ModuleCard* card = window.first_card();
        expect(card != nullptr, "found a module card");
        if (card != nullptr) {
            QWidget* settings = card->settings_area();
            expect(settings != nullptr && !settings->isVisible(), "settings start collapsed");
            
            emit card->gear_button()->clicked();
            for (int i = 0; i < 40; ++i) {
                QApplication::processEvents();
                QThread::msleep(5);
            }
            expect(settings->isVisible() && settings->height() > 0, "one click expands");
            emit card->gear_button()->clicked();
            for (int i = 0; i < 40; ++i) {
                QApplication::processEvents();
                QThread::msleep(5);
            }
            expect(!settings->isVisible(), "second click collapses");
        }
    }

    std::printf("%s selftest (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}

void load_fonts() {
    for (const QString& base :
         {QStringLiteral("assets/fonts"), QStringLiteral("../assets/fonts")}) {
        QDir dir(base);
        if (!dir.exists()) continue;
        for (const QString& file : dir.entryList({"*.ttf"}, QDir::Files)) {
            QFontDatabase::addApplicationFont(dir.filePath(file));
        }
        break;
    }
}

QString style_sheet() {
    return QString(R"(
        #panel { background: transparent; border-radius: %1px; }
        #sidebar { background: transparent; }
        #divider { background: rgba(255,255,255,0.05); }
        #brand { color: %2; font-size: 11.5px; font-weight: 600; }
        #closeBtn { color: %2; background: transparent; border: none; font-size: 14px; }
        #closeBtn:hover { color: %3; }
        QComboBox { background: %4; border: none; border-radius: 6px; padding: 2px 8px;
                    color: %5; font-size: 11.5px; }
        QComboBox::drop-down { border: none; width: 16px; }
        QComboBox QAbstractItemView { background: %4; color: %5; selection-background-color: %6; }
        QLineEdit { background: %4; border: none; border-radius: 6px; padding: 2px 8px;
                    color: %5; font-size: 11.5px; }
        QSlider::groove:horizontal { height: 4px; background: %4; border-radius: 2px; }
        QSlider::handle:horizontal { width: 12px; height: 12px; margin: -4px 0;
                                     border-radius: 6px; background: %6; }
    )")
        .arg(theme::kRadius)
        .arg(theme::brand().name(), theme::text().name(), theme::card().name(),
             theme::text().name(), theme::accent().name());
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    load_fonts();
    app.setFont(QFont(theme::fontFamily()));
    app.setStyleSheet(style_sheet());

    core::ConfigManager cfg("config.json");

    ClientWindow window(cfg);
    window.enable_acrylic();
    window.show();
    app.processEvents();

    for (int i = 1; i < argc; ++i) {
        if (QString(argv[i]) == "--selftest") return selftest(window);
        if (QString(argv[i]) != "--screenshot" || i + 1 >= argc) continue;
        const int page = (i + 2 < argc) ? QString(argv[i + 2]).toInt() : 0;
        window.show_page(page);
        app.processEvents();
        QPixmap shot(window.size());
        shot.fill(Qt::transparent);
        window.render(&shot);
        shot.save(QString::fromLocal8Bit(argv[i + 1]), "PNG");
        return 0;
    }

    return app.exec();
}
