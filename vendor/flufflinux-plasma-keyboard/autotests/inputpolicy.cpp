// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include <QtTest>
#include "../src/inputpolicy.h"
#include "../src/inputplugin.h"
#include <climits>

class InputPolicyTest : public QObject
{
    Q_OBJECT
private slots:
    void originalQtHints()
    {
        for (uint32_t hint = 0; hint < 1024; ++hint) {
            for (uint32_t purpose = 0; purpose < 15; ++purpose) {
                for (bool capitalization : {false, true}) {
                    Qt::InputMethodHints expected = Qt::ImhNoPredictiveText;
                    if (hint & InputPlugin::content_hint_password) expected |= Qt::ImhSensitiveData;
                    if (!(hint & InputPlugin::content_hint_auto_capitalization) || !capitalization) expected |= Qt::ImhNoAutoUppercase;
                    if (hint & InputPlugin::content_hint_lowercase) expected |= Qt::ImhPreferLowercase;
                    if (hint & InputPlugin::content_hint_uppercase) expected |= Qt::ImhPreferUppercase;
                    if (hint & InputPlugin::content_hint_hidden_text) expected |= Qt::ImhSensitiveData;
                    if (hint & InputPlugin::content_hint_sensitive_data) expected |= Qt::ImhSensitiveData;
                    if (hint & InputPlugin::content_hint_latin) expected |= Qt::ImhPreferLatin;
                    if (hint & InputPlugin::content_hint_multiline) expected |= Qt::ImhMultiLine;
                    switch (purpose) {
                    case InputPlugin::content_purpose_digits: expected |= Qt::ImhDigitsOnly; break;
                    case InputPlugin::content_purpose_number: expected |= Qt::ImhPreferNumbers; break;
                    case InputPlugin::content_purpose_phone: expected |= Qt::ImhDialableCharactersOnly; break;
                    case InputPlugin::content_purpose_url: expected |= Qt::ImhUrlCharactersOnly; break;
                    case InputPlugin::content_purpose_email: expected |= Qt::ImhEmailCharactersOnly; break;
                    case InputPlugin::content_purpose_password: expected |= Qt::ImhSensitiveData; break;
                    case InputPlugin::content_purpose_date: expected |= Qt::ImhDate; break;
                    case InputPlugin::content_purpose_time: expected |= Qt::ImhTime; break;
                    case InputPlugin::content_purpose_datetime: expected |= Qt::ImhDate | Qt::ImhTime; break;
                    case InputPlugin::content_purpose_terminal: expected |= Qt::ImhPreferLatin; break;
                    }
                    QCOMPARE(InputPolicy::hints(hint, purpose, capitalization), expected);
                }
            }
        }
    }
    void originalUnicodeByteSelections()
    {
        for (const auto &text : {QString(), QStringLiteral("abc"), QStringLiteral("aשלום日本語🙂z")}) {
            const auto bytes = text.toUtf8();
            for (uint32_t cursor = 0; cursor <= bytes.size(); ++cursor) {
                for (uint32_t anchor = 0; anchor <= bytes.size(); ++anchor) {
                    for (uint32_t kind = 0; kind < 4; ++kind) {
                        const auto range = fllm_input_byte_range(size_t(bytes.size()), cursor, anchor, kind);
                        const auto actual = QString::fromUtf8(bytes.mid(qsizetype(range.start), qsizetype(range.end - range.start)));
                        QString expected;
                        switch (kind) {
                        case 0: expected = QString::fromUtf8(bytes.mid(qMin(cursor, anchor), qMax(cursor, anchor) - qMin(cursor, anchor))); break;
                        case 1: expected = QString::fromUtf8(bytes.first(cursor)); break;
                        case 2: expected = QString::fromUtf8(bytes.mid(cursor)); break;
                        case 3: expected = QString::fromUtf8(bytes.first(anchor)); break;
                        }
                        QCOMPARE(actual, expected);
                        QCOMPARE(actual.size(), expected.size());
                    }
                }
            }
        }
    }
    void originalReplacementAndStyleRanges()
    {
        const QString text = QStringLiteral("aשלום日本語🙂z");
        for (int cursor = 0; cursor <= text.size(); ++cursor) {
            for (int start = -20; start <= 20; ++start) {
                for (int length = 0; length <= 20; ++length) {
                    for (bool style : {false, true}) {
                        const auto range = fllm_input_character_range(size_t(text.size()), size_t(cursor), start, length, style);
                        const auto originalStart = qBound(0, style ? start : cursor + start, int(text.size()));
                        const auto originalEnd = style ? qBound(0, start + length, int(text.size()))
                                                       : qBound(originalStart, originalStart + length, int(text.size()));
                        QCOMPARE(range.start, size_t(originalStart));
                        QCOMPARE(range.end, size_t(originalEnd));
                        QCOMPARE(text.first(qsizetype(range.start)).toUtf8(), text.first(originalStart).toUtf8());
                        QCOMPARE(text.first(qsizetype(range.end)).toUtf8(), text.first(originalEnd).toUtf8());
                    }
                }
            }
        }
        const auto extreme = fllm_input_character_range(size_t(text.size()), 1, INT_MAX, INT_MAX, false);
        QCOMPARE(extreme.start, size_t(text.size()));
        QCOMPARE(extreme.end, size_t(text.size()));
        const auto reversed = fllm_input_character_range(size_t(text.size()), 0, 4, -8, true);
        QVERIFY(reversed.end < reversed.start); // Adapter rejects instead of wrapping a protocol length.
        const auto outside = fllm_input_byte_range(size_t(text.toUtf8().size()), UINT32_MAX, 0, 2);
        QCOMPARE(outside.start, outside.end);
    }
    void originalNavigationAndForwarding()
    {
        for (bool arrow : {false, true}) for (bool enter : {false, true})
        for (bool enabled : {false, true}) for (bool active : {false, true})
        for (bool exposed : {false, true}) {
            QCOMPARE(fllm_input_navigation(arrow, enter, enabled, active, exposed), exposed && enabled && (arrow || (active && enter)));
        }
        for (bool ignored : {false, true}) for (bool empty : {false, true})
        for (bool enter : {false, true}) for (bool release : {false, true}) {
            const uint32_t expected = ignored ? 0 : empty || enter ? 1 : release ? 2 : 0;
            QCOMPARE(fllm_input_key_forward(ignored, empty, enter, release), expected);
        }
    }
};
QTEST_GUILESS_MAIN(InputPolicyTest)
#include "inputpolicy.moc"
