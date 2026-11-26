#pragma once

#include "oscilloscopecolours.h"
#include "pcmsource.h"

#include <QElapsedTimer>
#include <QWidget>

#include <array>

class QContextMenuEvent;
class QMenu;
class QResizeEvent;
class QTimerEvent;

/*!
 * Extracted from Fooyin's oscilloscope plugin (OscilloscopeWidget) and made
 * standalone: it renders a PCM window as an oscilloscope trace in a separate
 * window, without depending on the rest of the player.
 */
class OscilloscopeWidget : public QWidget
{
    Q_OBJECT

public:
    enum class DownmixMode : uint8_t
    {
        Stereo = 0,
        Mono
    };

    static constexpr int MinCurveDurationMs     = 25;
    static constexpr int MaxCurveDurationMs     = 1000;
    static constexpr int DefaultCurveDurationMs = 150;
    static constexpr std::array<int, 8> CurveDurationPresets{100, 200, 300, 400, 500, 600, 700, 800};
    static constexpr int MinZoomPercent     = 50;
    static constexpr int MaxZoomPercent     = 800;
    static constexpr int DefaultZoomPercent = 100;
    static constexpr int DefaultUpdateFps   = 30;
    static constexpr std::array<int, 9> ZoomPresets{50, 75, 100, 150, 200, 300, 400, 600, 800};

    struct ConfigData
    {
        int curveDurationMs{DefaultCurveDurationMs};
        int zoomPercent{DefaultZoomPercent};
        int updateFps{DefaultUpdateFps};
        DownmixMode downmixMode{DownmixMode::Stereo};
        bool showZeroLine{false};
        Colours colours;
    };

    explicit OscilloscopeWidget(QWidget* parent = nullptr);
    ~OscilloscopeWidget() override;

    void showStandaloneWindow(const QString& title, const QString& stateKey);

    [[nodiscard]] ConfigData defaultConfig() const;
    [[nodiscard]] const ConfigData& currentConfig() const;
    void applyConfig(const ConfigData& config);

    [[nodiscard]] QSize minimumSizeHint() const override;
    [[nodiscard]] QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void timerEvent(QTimerEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void setOrientation(Qt::Orientation orientation);
    void updateOrientation();
    void loadState(const QString& stateKey);
    void saveState(const QString& stateKey);

    void updateTimer();
    void tick();

    [[nodiscard]] int displayedLanes() const;
    [[nodiscard]] Qt::Orientation automaticOrientation() const;

    void paint(QPainter& painter, const QRect& rect, const QPalette& palette) const;

    PcmSource m_source;
    ConfigData m_config;
    Qt::Orientation m_orientation{Qt::Horizontal};
    bool m_autoOrientation{true};
    PcmWindow m_window;
    bool m_active{true};

    int m_updateTimerId{-1};
    QElapsedTimer m_clock;
    QString m_stateKey;
};
