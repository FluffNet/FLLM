// SPDX-License-Identifier: GPL-2.0-or-later
#include "DisplayScaleBridge.h"
#include "KeyboardController.h"
#include "LoginDisplay.h"

#include <KScreen/Config>
#include <KScreen/GetConfigOperation>
#include <KScreen/Output>
#include <KScreen/SetConfigOperation>

// Matches Display in display_scale.rs.
struct DisplayMetrics {
    const char *name;
    double current, scale;
    int position[2], pixels[2];
};
extern "C" bool fllm_scale_displays(DisplayMetrics *data, size_t count);

DisplayScaleBridge::DisplayScaleBridge(KeyboardController *keyboard, bool enabled, QObject *parent)
    : QObject(parent), m_keyboard(keyboard), m_enabled(enabled)
{
}

void DisplayScaleBridge::refresh()
{
    if (!m_enabled) return;
    auto *read = new KScreen::GetConfigOperation(KScreen::ConfigOperation::NoEDID, this);
    connect(read, &KScreen::ConfigOperation::finished, this, [this](KScreen::ConfigOperation *operation) {
        if (operation->hasError() || !operation->config()) {
            qWarning() << "Could not query greeter displays:" << operation->errorString();
            Q_EMIT finished();
            return;
        }
        // The selected account can change while the Wayland request is pending.
        if (!m_keyboard->localeResolved()) {
            Q_EMIT finished();
            return;
        }
        const auto config = operation->config()->clone();
        const auto outputs = config->connectedOutputs();
        QStringList names;
        for (const auto &output : outputs) {
            if (output->isEnabled()) names.append(output->name());
        }
        const auto scales = loginDisplaySetup(names, m_keyboard->displaySetups()).value("scales").toMap();
        QList<QByteArray> connectors;
        QList<DisplayMetrics> metrics;
        QList<KScreen::OutputPtr> active;
        for (const auto &output : outputs) {
            if (!output->isEnabled()) continue;
            active.append(output);
            connectors.append(output->name().toUtf8());
            auto size = output->enforcedModeSize();
            if (!output->isHorizontal()) size.transpose();
            metrics.append(DisplayMetrics{connectors.last().constData(), output->scale(),
                scales.value(output->name()).toDouble(), {output->pos().x(), output->pos().y()}, {size.width(), size.height()}});
        }
        if (!fllm_scale_displays(metrics.data(), metrics.size())) {
            Q_EMIT finished();
            return;
        }
        for (qsizetype i = 0; i < active.size(); ++i) {
            active[i]->setScale(metrics[i].scale);
            active[i]->setPos(QPoint(metrics[i].position[0], metrics[i].position[1]));
        }
        auto *write = new KScreen::SetConfigOperation(config, this);
        connect(write, &KScreen::ConfigOperation::finished, this, [this](KScreen::ConfigOperation *op) {
            if (op->hasError()) qWarning() << "Could not apply greeter display scaling:" << op->errorString();
            Q_EMIT finished();
        });
    });
}
