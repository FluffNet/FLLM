/*
 * PAM authentication backend
 * SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */

#if !defined(PAMBACKEND_H)
#define PAMBACKEND_H

#include "AuthMessages.h"
#include "Constants.h"
#include "core.h"
#include <memory>

#include <QtCore/QObject>

#include <security/pam_appl.h>

namespace PLASMALOGIN
{
class HelperApp;
class PamHandle;
class PamBackend;
class PamData
{
public:
    PamData();

    bool insertPrompt(const struct pam_message *msg, bool predict = true);
    Auth::Info handleInfo(const struct pam_message *msg, bool predict);

    Request getRequest() const;
    bool completeRequest(const Request &request);

    QByteArray getResponse(const struct pam_message *msg);

private:
    std::unique_ptr<FllmPamData, decltype(&fllm_pam_data_free)> m_state;

};

class PamBackend : public QObject
{
    Q_OBJECT
public:
    explicit PamBackend(HelperApp *parent);
    virtual ~PamBackend();
    int converse(int n, const struct pam_message **msg, struct pam_response **resp);
    void setAutologin(bool on = true);
    void setGreeter(bool on = true);

public slots:
    bool start(const QString &user = QString());
    bool authenticate();
    bool openSession();
    bool closeSession();

    QString userName();

private:
    HelperApp *m_app{nullptr};
    bool m_autologin{false};
    bool m_greeter{false};
    PamData *m_data{nullptr};
    PamHandle *m_pam{nullptr};
};
}

#endif // PAMBACKEND_H
