#include "VaultMedia.h"
#include "MediaProvider.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"

QString VaultMedia::urlOf(const QVariantMap &file) {
    return QString("image://%1/%2/%3").arg(provider, file["modified"].toString(), file["id"].toString());
}

MediaProvider *VaultMedia::create(HttpClient *http, const WorkspaceStore &workspace, const QString &directory) {
    const auto source = [&workspace](const QString &id) {
        return VaultQueries::fileUrl(workspace.filePaths().value(id.section('/', 1)));
    };
    return new MediaProvider(http, source, directory, 256 << 20, 32 << 20);
}
