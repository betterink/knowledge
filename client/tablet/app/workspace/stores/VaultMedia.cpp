#include "VaultMedia.h"
#include "MediaProvider.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"

QString VaultMedia::urlOf(const QVariantMap &file) {
    return QString("image://%1/%2/%3").arg(provider, file["modified"].toString(), file["id"].toString());
}

QString VaultMedia::urlOf(const QVariantMap &pdf, const QString &page) { return urlOf(pdf) + '/' + page; }

MediaProvider *VaultMedia::create(HttpClient *http, const WorkspaceStore &workspace, const QString &directory) {
    const auto source = [&workspace](const QString &id) {
        const QString path = workspace.filePaths().value(id.section('/', 1, 1)), page = id.section('/', 2);
        return page.isEmpty() ? VaultQueries::fileUrl(path) : VaultQueries::pdfPageUrl(path, page);
    };
    return new MediaProvider(http, source, directory, 256 << 20, 32 << 20);
}
