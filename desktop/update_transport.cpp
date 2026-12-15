// SPDX-License-Identifier: GPL-3.0-only
#include "update_internal.hpp"
#include <QElapsedTimer>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSslSocket>
#include <QTimer>

namespace ui::updates::detail {
// Runs exclusively in the updater worker. Never use a web view, cookies,
// user GitHub credentials or the system shell as a download transport.
QByteArray fetch(const QUrl& initial, qint64 limit, const Stop& stop, const Received& received) {
    checkpoint(stop);
    const bool metadata=initial.host()=="api.github.com";
    bool trusted=false;
    for (const auto& spec : allowlist()) {
        if (metadata) {
            trusted|=limit==metadataLimit && initial==QUrl("https://api.github.com/repos/"+
                                                            spec.repo()+"/releases/latest");
        } else {
            const auto version=initial.path().section('/',-2,-2).mid(1);
            if (!validVersion(version)) continue;
            const auto path=spec.page()+"/download/v"+version+"/"+spec.filename(platform(),version);
            trusted|=limit>0 && limit<=(spec.studio()?192:64)*MiB && initial==QUrl(path);
        }
    }
    require(trusted, "Unexpected update source.");
    require(QSslSocket::supportsSsl(), "HTTPS is unavailable. Use the official releases page.");
    QElapsedTimer elapsed;
    elapsed.start();
    QNetworkAccessManager network;
    QUrl url=initial;
    for (int attempt=0; attempt<4; ++attempt) {
        checkpoint(stop);
        QNetworkRequest request(url);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
        request.setAttribute(QNetworkRequest::Http2AllowedAttribute,false);
        request.setRawHeader("User-Agent","AyaoriStudio-Updater");
        request.setRawHeader("Accept-Encoding","identity");
        if (metadata) request.setRawHeader("Accept","application/vnd.github+json");
        request.setTransferTimeout(metadata?20000:30000);
        QEventLoop loop;
        QTimer poll;
        QByteArray bytes;
        QString error;
        auto reply=network.get(request);
        reply->setReadBufferSize(64*1024);
        const auto status=[&] {
            return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        };
        auto consume=[&] {
            if (!reply->isOpen() || !error.isEmpty()) return;
            if (status()!=200) {
                reply->readAll(); // never mix an error or redirect body into a ZIP
                return;
            }
            const auto encoding=reply->rawHeader("Content-Encoding").toLower();
            if ((!encoding.isEmpty() && encoding!="identity") ||
                reply->header(QNetworkRequest::ContentLengthHeader).toLongLong()>limit ||
                reply->bytesAvailable()>limit-bytes.size()) {
                error="Unexpected encoding or oversized download.";
                reply->abort();
                return;
            }
            bytes+=reply->readAll();
            if (bytes.size()>limit) {
                error="The download exceeded its published size.";
                reply->abort();
            } else if (received) received(bytes.size());
        };
        QObject::connect(reply,&QNetworkReply::readyRead,&loop,consume);
        QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
        QObject::connect(&poll,&QTimer::timeout,&loop,[&] {
            if (stop.load() || elapsed.elapsed()>(metadata?25000:120000)) {
                error="The connection timed out. Check your network and try again.";
                reply->abort();
                loop.quit();
            }
        });
        poll.start(40);
        if (!reply->isFinished()) loop.exec();
        poll.stop();
        checkpoint(stop);
        consume();
        require(error.isEmpty(),error);
        if (metadata && status()==404) return {};
        if (status()==301 || status()==302 || status()==303 || status()==307 || status()==308) {
            const auto next=reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
            require(!metadata && allowedRedirect(next), "Unexpected release redirect.");
            url=next;
            continue;
        }
        require(status()!=403 && status()!=429, "GitHub is limiting requests. Please try again later.");
        require(reply->error()!=QNetworkReply::TimeoutError &&
                reply->error()!=QNetworkReply::OperationCanceledError,
                "The connection timed out. Check your network and try again.");
        require(reply->error()==QNetworkReply::NoError && status()==200 && !bytes.isEmpty(),
                "Could not reach the official release. Check your connection and try again.");
        return bytes;
    }
    throw Problem{"Too many redirects from the official release."};
}
} // namespace ui::updates::detail
