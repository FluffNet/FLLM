// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include <QtTest>
#include "../src/overlay/prefixquerytrigger.h"
#include "../src/overlay/textexpansiontrigger.h"
class TextTriggersTest:public QObject {
    Q_OBJECT
private slots:
    void prefixMatchesOriginalQtPolicyAndRemainsDisabled() {
        PrefixQueryTrigger trigger;QVERIFY(!trigger.isEnabled());
        const QStringList inputs{QString(),QStringLiteral(":"),QStringLiteral(":x"),QStringLiteral(":word"),QStringLiteral(":first :last rest"),QStringLiteral("@שלום\u2003later"),QStringLiteral("@🙂\tword"),QStringLiteral("אבדיקה\u00a0end"),QStringLiteral(":new\nline"),QStringLiteral(":x"),QString()};
        for(QChar prefix:{QChar(':'),QChar('@'),QChar(0x05d0)})for(int minimum:{-1,0,1,2,9}){
            trigger.reset();trigger.setPrefix(prefix);trigger.setMinQueryLength(minimum);QCOMPARE(trigger.prefix(),prefix);QCOMPARE(trigger.minQueryLength(),minimum);
            bool active=false;
            for(const auto &text:inputs){
                QString query;const auto position=text.lastIndexOf(prefix);
                if(position>=0)for(qsizetype i=position+1;i<text.size()&&!text.at(i).isSpace();++i)query+=text.at(i);
                OverlayAction action=OverlayAction::None;
                if(!query.isEmpty()&&query.length()>=minimum){action=OverlayAction::OpenOverlay;active=true;}
                else if(active&&query.isEmpty()){action=OverlayAction::CloseOverlay;active=false;}
                const auto result=trigger.processEvent(OverlayInputEvent::TextCommitted,nullptr,text,nullptr);
                QCOMPARE(result.action,action);QVERIFY(!result.consumeEvent);
                if(action==OverlayAction::OpenOverlay)QCOMPARE(result.query,query);
            }
        }
        QVERIFY(trigger.candidates(QStringLiteral("word")).isEmpty());QVERIFY(!trigger.isEnabled());
    }
    void expansionPreservesUtf16LengthBoundariesLongestAndCancellation() {
        TextExpansionTrigger trigger;QVERIFY(!trigger.isEnabled());QCOMPARE(trigger.triggerKey(),Qt::Key_Tab);QVERIFY(trigger.requiresTriggerKey());
        trigger.addExpansion(QStringLiteral("brb"),QStringLiteral("be right back"));trigger.addExpansion(QStringLiteral("long brb"),QStringLiteral("longer"));
        trigger.addExpansion(QStringLiteral("🙂"),QStringLiteral("Unicode"));
        QKeyEvent tab(QEvent::KeyPress,Qt::Key_Tab,Qt::NoModifier),other(QEvent::KeyPress,Qt::Key_A,Qt::NoModifier);
        auto result=trigger.processEvent(OverlayInputEvent::TextCommitted,nullptr,QStringLiteral("long brb"),nullptr);QCOMPARE(result.action,OverlayAction::None);
        result=trigger.processEvent(OverlayInputEvent::KeyPress,&tab,{},nullptr);QCOMPARE(result.action,OverlayAction::ReplaceText);QCOMPARE(result.commitText,QStringLiteral("longer"));QCOMPARE(result.deleteBeforeCursor,8);QVERIFY(result.consumeEvent);
        trigger.processEvent(OverlayInputEvent::TextCommitted,nullptr,QStringLiteral("brb"),nullptr);trigger.processEvent(OverlayInputEvent::KeyPress,&other,{},nullptr);
        QCOMPARE(trigger.processEvent(OverlayInputEvent::KeyPress,&tab,{},nullptr).action,OverlayAction::None);
        trigger.setRequiresTriggerKey(false);QVERIFY(!trigger.requiresTriggerKey());
        QCOMPARE(trigger.processEvent(OverlayInputEvent::TextCommitted,nullptr,QStringLiteral("prefixbrb"),nullptr).action,OverlayAction::None);
        result=trigger.processEvent(OverlayInputEvent::TextCommitted,nullptr,QStringLiteral("word\u2003🙂"),nullptr);QCOMPARE(result.commitText,QStringLiteral("Unicode"));QCOMPARE(result.deleteBeforeCursor,2);
        trigger.removeExpansion(QStringLiteral("🙂"));QCOMPARE(trigger.processEvent(OverlayInputEvent::TextCommitted,nullptr,QStringLiteral("🙂"),nullptr).action,OverlayAction::None);
        trigger.setRequiresTriggerKey(true);trigger.setTriggerKey(Qt::Key_Space);QCOMPARE(trigger.triggerKey(),Qt::Key_Space);
        trigger.processEvent(OverlayInputEvent::TextCommitted,nullptr,QStringLiteral("brb"),nullptr);trigger.reset();
        QKeyEvent space(QEvent::KeyPress,Qt::Key_Space,Qt::NoModifier);QCOMPARE(trigger.processEvent(OverlayInputEvent::KeyPress,&space,{},nullptr).action,OverlayAction::None);
        QVERIFY(!trigger.isEnabled());
    }
};
QTEST_GUILESS_MAIN(TextTriggersTest)
#include "texttriggers.moc"
