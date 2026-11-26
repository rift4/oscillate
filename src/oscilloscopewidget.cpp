#include "oscilloscopewidget.h"

#include <QAction>
#include <QActionGroup>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QJsonObject>
#include <QMenu>
#include <QPainter>
#include <QPolygonF>
#include <QResizeEvent>
#include <QSettings>
#include <QTimerEvent>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

using namespace Qt::StringLiterals;

namespace {
const auto CurveDurationKey    = u"Oscilloscope/CurveDurationMs"_s;
const auto ZoomKey             = u"Oscilloscope/ZoomPercent"_s;
const auto UpdateFpsKey        = u"Oscilloscope/UpdateFps"_s;
const auto DownmixModeKey      = u"Oscilloscope/DownmixMode"_s;
const auto ShowZeroLineKey     = u"Oscilloscope/ShowZeroLine"_s;
const auto BackgroundColourKey = u"Oscilloscope/BackgroundColour"_s;
const auto WaveformColourKey   = u"Oscilloscope/WaveformColour"_s;
const auto ZeroLineColourKey   = u"Oscilloscope/ZeroLineColour"_s;

constexpr auto StereoLaneGapPx  = 4.0F;
constexpr auto MinLanePaddingPx = 2.0F;
constexpr auto LanePaddingRatio = 0.05F;

QSettings* appSettings()
{
    static QSettings settings{u"Oscillate"_s, u"Oscilloscope"_s};
    return &settings;
}
} // namespace

OscilloscopeWidget::OscilloscopeWidget(QWidget* parent)
    : QWidget{parent}
{
    setAttribute(Qt::WA_DeleteOnClose);

    m_source.start();
    if(!m_source.errorString().isEmpty()) {
        qWarning("Oscilloscope: system audio capture failed: %s", qPrintable(m_source.errorString()));
    }

    m_config = defaultConfig();
    applyConfig(m_config);
    m_clock.start();
}

OscilloscopeWidget::~OscilloscopeWidget()
{
    if(m_updateTimerId >= 0) {
        killTimer(m_updateTimerId);
    }
}

void OscilloscopeWidget::showStandaloneWindow(const QString& title, const QString& stateKey)
{
    m_stateKey = stateKey;
    setAttribute(Qt::WA_TranslucentBackground, true);
    setWindowTitle(title);

    loadState(stateKey);

    show();
    raise();
    activateWindow();
}

OscilloscopeWidget::ConfigData OscilloscopeWidget::defaultConfig() const
{
    ConfigData config{};
    const auto* settings = appSettings();

    config.curveDurationMs = settings->value(CurveDurationKey, config.curveDurationMs).toInt();
    config.zoomPercent     = settings->value(ZoomKey, config.zoomPercent).toInt();
    config.updateFps       = settings->value(UpdateFpsKey, config.updateFps).toInt();
    config.downmixMode = static_cast<DownmixMode>(
        settings->value(DownmixModeKey, static_cast<int>(config.downmixMode)).toInt());
    config.showZeroLine = settings->value(ShowZeroLineKey, config.showZeroLine).toBool();

    const auto loadColour = [&settings](const QString& key) {
        const QColor colour{settings->value(key).toString()};
        return colour.isValid() ? std::optional<QColor>{colour} : std::nullopt;
    };
    if(const auto colour = loadColour(BackgroundColourKey)) {
        config.colours.setColour(Colours::Type::Background, *colour);
    }
    if(const auto colour = loadColour(WaveformColourKey)) {
        config.colours.setColour(Colours::Type::Waveform, *colour);
    }
    if(const auto colour = loadColour(ZeroLineColourKey)) {
        config.colours.setColour(Colours::Type::ZeroLine, *colour);
    }

    return config;
}

const OscilloscopeWidget::ConfigData& OscilloscopeWidget::currentConfig() const
{
    return m_config;
}

void OscilloscopeWidget::applyConfig(const ConfigData& config)
{
    ConfigData validated{config};

    validated.curveDurationMs = std::clamp(validated.curveDurationMs, MinCurveDurationMs, MaxCurveDurationMs);
    validated.zoomPercent     = std::clamp(validated.zoomPercent, MinZoomPercent, MaxZoomPercent);
    validated.updateFps       = std::clamp(validated.updateFps, 1, 240);

    m_config = std::move(validated);

    updateTimer();
    update();
}

QSize OscilloscopeWidget::minimumSizeHint() const
{
    if(m_autoOrientation) {
        return {8, 8};
    }
    return m_orientation == Qt::Horizontal ? QSize{24, 8} : QSize{8, 24};
}

QSize OscilloscopeWidget::sizeHint() const
{
    return m_orientation == Qt::Horizontal ? QSize{600, 160} : QSize{160, 600};
}

void OscilloscopeWidget::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter{this};
    painter.setRenderHint(QPainter::Antialiasing, false);
    paint(painter, rect(), palette());
}

void OscilloscopeWidget::resizeEvent(QResizeEvent* event)
{
    updateOrientation();
    QWidget::resizeEvent(event);
}

void OscilloscopeWidget::timerEvent(QTimerEvent* event)
{
    if(event->timerId() == m_updateTimerId) {
        tick();
        return;
    }
    QWidget::timerEvent(event);
}

void OscilloscopeWidget::contextMenuEvent(QContextMenuEvent* event)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);

    auto* zeroLineAction = menu->addAction(tr("Show zero line"));
    zeroLineAction->setCheckable(true);
    zeroLineAction->setChecked(m_config.showZeroLine);
    QObject::connect(zeroLineAction, &QAction::triggered, this, [this](bool checked) {
        auto config{m_config};
        config.showZeroLine = checked;
        applyConfig(config);
    });

    auto* downmixMenu  = menu->addMenu(tr("Downmix mode"));
    auto* downmixGroup = new QActionGroup(downmixMenu);
    downmixGroup->setExclusive(true);

    const auto addDownmixAction = [this, downmixMenu, downmixGroup](const QString& text, DownmixMode mode) {
        auto* action = downmixMenu->addAction(text);
        action->setActionGroup(downmixGroup);
        action->setCheckable(true);
        action->setChecked(m_config.downmixMode == mode);
        QObject::connect(action, &QAction::triggered, this, [this, mode]() {
            auto config{m_config};
            config.downmixMode = mode;
            applyConfig(config);
        });
    };

    addDownmixAction(tr("Stereo"), DownmixMode::Stereo);
    addDownmixAction(tr("Mono"), DownmixMode::Mono);

    auto* durationMenu  = menu->addMenu(tr("Curve duration"));
    auto* durationGroup = new QActionGroup(durationMenu);
    durationGroup->setExclusive(true);

    for(const int durationMs : CurveDurationPresets) {
        auto* action = durationMenu->addAction(tr("%1 ms").arg(durationMs));
        action->setActionGroup(durationGroup);
        action->setCheckable(true);
        action->setChecked(m_config.curveDurationMs == durationMs);
        QObject::connect(action, &QAction::triggered, this, [this, durationMs]() {
            auto config{m_config};
            config.curveDurationMs = durationMs;
            applyConfig(config);
        });
    }

    auto* zoomMenu  = menu->addMenu(tr("Zoom"));
    auto* zoomGroup = new QActionGroup(zoomMenu);
    zoomGroup->setExclusive(true);

    for(const int zoomPercent : ZoomPresets) {
        auto* action = zoomMenu->addAction(tr("%1%").arg(zoomPercent));
        action->setActionGroup(zoomGroup);
        action->setCheckable(true);
        action->setChecked(m_config.zoomPercent == zoomPercent);
        QObject::connect(action, &QAction::triggered, this, [this, zoomPercent]() {
            auto config{m_config};
            config.zoomPercent = zoomPercent;
            applyConfig(config);
        });
    }

    auto* orientationMenu = menu->addMenu(tr("Orientation"));
    auto* orientationGroup = new QActionGroup(orientationMenu);
    orientationGroup->setExclusive(true);

    const auto addOrientationAction = [this, orientationMenu, orientationGroup](const QString& text,
                                                                              std::optional<Qt::Orientation> value) {
        auto* action = orientationMenu->addAction(text);
        action->setActionGroup(orientationGroup);
        action->setCheckable(true);
        const bool checked = value ? m_orientation == *value : m_autoOrientation;
        action->setChecked(checked);
        QObject::connect(action, &QAction::triggered, this, [this, value]() {
            m_autoOrientation = !value.has_value();
            if(value) {
                setOrientation(*value);
            }
            else {
                updateOrientation();
            }
        });
    };

    addOrientationAction(tr("Automatic"), std::nullopt);
    addOrientationAction(tr("Horizontal"), Qt::Horizontal);
    addOrientationAction(tr("Vertical"), Qt::Vertical);

    menu->popup(event->globalPos());
}

void OscilloscopeWidget::closeEvent(QCloseEvent* event)
{
    saveState(m_stateKey);
    QWidget::closeEvent(event);
}

Qt::Orientation OscilloscopeWidget::automaticOrientation() const
{
    return width() >= height() ? Qt::Horizontal : Qt::Vertical;
}

int OscilloscopeWidget::displayedLanes() const
{
    return m_config.downmixMode == DownmixMode::Mono ? 1 : 2;
}

void OscilloscopeWidget::setOrientation(Qt::Orientation orientation)
{
    if(std::exchange(m_orientation, orientation) == orientation) {
        return;
    }
    updateGeometry();
    update();
}

void OscilloscopeWidget::updateOrientation()
{
    if(!m_autoOrientation) {
        return;
    }
    setOrientation(automaticOrientation());
}

void OscilloscopeWidget::updateTimer()
{
    if(m_updateTimerId >= 0) {
        killTimer(m_updateTimerId);
        m_updateTimerId = -1;
    }

    const int intervalMs = std::max(1, 1000 / std::max(1, m_config.updateFps));
    m_updateTimerId       = startTimer(intervalMs, Qt::PreciseTimer);
}

void OscilloscopeWidget::tick()
{
    if(!m_active) {
        return;
    }

    const auto nowMs = static_cast<uint64_t>(m_clock.elapsed());

    PcmWindow window;
    if(m_source.fillWindow(window, nowMs, static_cast<uint64_t>(m_config.curveDurationMs))) {
        m_window = std::move(window);
        update();
    }
}

void OscilloscopeWidget::loadState(const QString& stateKey)
{
    if(stateKey.isEmpty()) {
        return;
    }

    QJsonObject state{appSettings()->value(stateKey).toJsonObject()};
    if(state.isEmpty()) {
        return;
    }

    ConfigData config{m_config};
    config.curveDurationMs = state.value("CurveDurationMs"_L1).toInt(config.curveDurationMs);
    config.zoomPercent     = state.value("ZoomPercent"_L1).toInt(config.zoomPercent);
    config.updateFps       = state.value("UpdateFps"_L1).toInt(config.updateFps);
    config.downmixMode
        = static_cast<DownmixMode>(state.value("DownmixMode"_L1).toInt(static_cast<int>(config.downmixMode)));
    config.showZeroLine = state.value("ShowZeroLine"_L1).toBool(config.showZeroLine);
    applyConfig(config);

    if(state.contains("Orientation"_L1)) {
        const auto orientation = static_cast<Qt::Orientation>(state.value("Orientation"_L1).toInt());
        if(orientation == Qt::Horizontal || orientation == Qt::Vertical) {
            m_autoOrientation = false;
            setOrientation(orientation);
        }
    }

    if(const QByteArray geometry = QByteArray::fromBase64(state.value("Geometry"_L1).toString().toUtf8());
       !geometry.isEmpty()) {
        restoreGeometry(geometry);
    }
}

void OscilloscopeWidget::saveState(const QString& stateKey)
{
    if(stateKey.isEmpty()) {
        return;
    }

    QJsonObject state;
    state["CurveDurationMs"_L1] = m_config.curveDurationMs;
    state["ZoomPercent"_L1]     = m_config.zoomPercent;
    state["UpdateFps"_L1]       = m_config.updateFps;
    state["DownmixMode"_L1]     = static_cast<int>(m_config.downmixMode);
    state["ShowZeroLine"_L1]    = m_config.showZeroLine;
    state["Orientation"_L1]     = static_cast<int>(m_orientation);
    state["Geometry"_L1]        = QString::fromUtf8(saveGeometry().toBase64());

    appSettings()->setValue(stateKey, state);
    appSettings()->sync();
}

void OscilloscopeWidget::paint(QPainter& painter, const QRect& rect, const QPalette& palette) const
{
    const Colours customColours{m_config.colours};
    const QColor background = customColours.colour(Colours::Type::Background, palette);
    const QColor waveform   = customColours.colour(Colours::Type::Waveform, palette);
    const QColor zeroLine   = customColours.colour(Colours::Type::ZeroLine, palette);

    painter.fillRect(rect, Qt::transparent);
    if(background.alpha() > 0) {
        painter.fillRect(rect, background);
    }

    const int laneCount = displayedLanes();
    if(rect.width() <= 0 || rect.height() <= 0 || laneCount <= 0) {
        return;
    }

    const bool horizontal = m_orientation == Qt::Horizontal;
    const float gap       = laneCount == 2 ? StereoLaneGapPx : 0.0F;
    const float laneSize
        = std::max(1.0F, ((horizontal ? static_cast<float>(rect.height()) : static_cast<float>(rect.width())) - gap)
                             / static_cast<float>(laneCount));

    QPen zeroPen{zeroLine};
    zeroPen.setCosmetic(true);

    for(int lane{0}; lane < laneCount; ++lane) {
        const float laneStart = (horizontal ? static_cast<float>(rect.top()) : static_cast<float>(rect.left()))
                              + (static_cast<float>(lane) * (laneSize + gap));
        const float centerX   = horizontal ? 0.0F : laneStart + (laneSize * 0.5F);
        const float centerY   = horizontal ? laneStart + (laneSize * 0.5F) : 0.0F;

        if(m_config.showZeroLine) {
            painter.setPen(zeroPen);
            if(horizontal) {
                painter.drawLine(
                    QLineF{static_cast<float>(rect.left()), centerY, static_cast<float>(rect.right()), centerY});
            }
            else {
                painter.drawLine(
                    QLineF{centerX, static_cast<float>(rect.top()), centerX, static_cast<float>(rect.bottom())});
            }
        }

        if(!m_window.isValid() || m_window.channelCount <= 0 || m_window.frameCount <= 0) {
            continue;
        }

        const float lanePadding = std::max(MinLanePaddingPx, laneSize * LanePaddingRatio);
        const float amplitude   = std::max(1.0F, ((laneSize - (lanePadding * 2.0F)) * 0.5F));
        const auto& samples     = m_window.samples;
        const int channels      = m_window.channelCount;
        const int frames        = m_window.frameCount;

        QPen waveformPen{waveform};
        waveformPen.setCosmetic(true);
        waveformPen.setCapStyle(Qt::RoundCap);
        painter.setPen(waveformPen);

        const int channelIndex
            = m_config.downmixMode == DownmixMode::Mono || channels == 1 ? 0 : std::min(lane, channels - 1);
        const float zoom    = static_cast<float>(m_config.zoomPercent) / 100.0F;
        const auto sampleAt = [&](size_t frameIndex) {
            return samples[(frameIndex * static_cast<size_t>(channels)) + static_cast<size_t>(channelIndex)] * zoom;
        };

        QPolygonF points;
        const int deviceAxis
            = std::max(1, qRound(static_cast<qreal>(horizontal ? rect.width() : rect.height()) * devicePixelRatioF()));
        const int pointCount = std::min(frames, deviceAxis);
        points.reserve(pointCount);

        const float axisScale = pointCount > 1 ? static_cast<float>((horizontal ? rect.width() : rect.height()) - 1)
                                                     / static_cast<float>(pointCount - 1)
                                               : 0.0F;
        for(int pointIndex{0}; pointIndex < pointCount; ++pointIndex) {
            float sampleValue{0.0F};
            if(pointCount == frames) {
                sampleValue = sampleAt(static_cast<size_t>(pointIndex));
            }
            else {
                const int beginFrame = static_cast<int>((static_cast<qint64>(pointIndex) * frames) / pointCount);
                const int endFrame   = static_cast<int>((static_cast<qint64>(pointIndex + 1) * frames) / pointCount);
                double sum{0.0};
                for(int frameIndex{beginFrame}; frameIndex < endFrame; ++frameIndex) {
                    sum += static_cast<double>(sampleAt(static_cast<size_t>(frameIndex)));
                }
                sampleValue = static_cast<float>(sum / static_cast<double>(endFrame - beginFrame));
            }

            const float drawX = horizontal
                                  ? static_cast<float>(rect.left()) + (static_cast<float>(pointIndex) * axisScale)
                                  : centerX + (sampleValue * amplitude);
            const float drawY = horizontal
                                  ? centerY - (sampleValue * amplitude)
                                  : static_cast<float>(rect.top()) + (static_cast<float>(pointIndex) * axisScale);
            points.append(QPointF{drawX, drawY});
        }

        if(points.size() > 1) {
            painter.drawPolyline(points);
        }
        else if(!points.isEmpty()) {
            painter.drawPoint(points.constFirst());
        }
    }
}
