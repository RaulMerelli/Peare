#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <functional>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#endif

namespace peare { namespace localfiles {

struct DirectoryListing {
    QFileInfoList entries;
    QString error;
    bool stopped = false;
};

#ifdef Q_OS_WIN
inline QString nativePath(const QString& path) {
    const QString absolute = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    if (absolute.startsWith(QStringLiteral("\\\\?\\"))) return absolute;
    if (absolute.startsWith(QStringLiteral("\\\\")))
        return QStringLiteral("\\\\?\\UNC\\") + absolute.mid(2);
    return QStringLiteral("\\\\?\\") + absolute;
}

inline QString systemError(DWORD code) {
    wchar_t* message = nullptr;
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
        FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    const auto cleanup = qScopeGuard([&] { if (message) LocalFree(message); });
    return length ? QString::fromWCharArray(message, int(length)).trimmed()
                  : QStringLiteral("System error %1").arg(qulonglong(code));
}
#endif

inline DirectoryListing readDirectory(const QString& path, const std::function<bool()>& cancelled) {
    DirectoryListing result;
    const auto stopped = [&] {
        result.stopped = cancelled && cancelled();
        return result.stopped;
    };
    if (stopped()) return result;
    const QDir directory(QFileInfo(path).absoluteFilePath());
    const auto failure = [&](const QString& detail) {
        result.error = QStringLiteral("Cannot list folder: %1\n%2")
            .arg(QDir::toNativeSeparators(directory.absolutePath()), detail);
    };
#ifdef Q_OS_WIN
    const QString native = nativePath(directory.absolutePath());
    const QString pattern = native + (native.endsWith(QLatin1Char('\\')) ? QStringLiteral("*") : QStringLiteral("\\*"));
    WIN32_FIND_DATAW data;
    HANDLE handle = FindFirstFileW(reinterpret_cast<LPCWSTR>(pattern.utf16()), &data);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD code = GetLastError();
        // https://learn.microsoft.com/windows/win32/api/fileapi/nf-fileapi-findfirstfilew
        if (code == ERROR_FILE_NOT_FOUND) {
            const DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) return result;
            code = attributes == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_DIRECTORY;
        }
        failure(systemError(code));
        return result;
    }
    const auto cleanup = qScopeGuard([&] { FindClose(handle); });
    do {
        if (stopped()) return result;
        const QString name = QString::fromWCharArray(data.cFileName);
        if (name != QStringLiteral(".") && name != QStringLiteral(".."))
            result.entries.append(QFileInfo(directory.filePath(name)));
    } while (FindNextFileW(handle, &data));
    const DWORD code = GetLastError();
    if (code != ERROR_NO_MORE_FILES) failure(systemError(code));
#else
    const QByteArray encoded = QFile::encodeName(directory.absolutePath());
    DIR* handle = opendir(encoded.constData());
    if (!handle) {
        failure(QString::fromLocal8Bit(std::strerror(errno)));
        return result;
    }
    const auto cleanup = qScopeGuard([&] { closedir(handle); });
    for (;;) {
        if (stopped()) return result;
        // https://man7.org/linux/man-pages/man3/readdir.3.html
        errno = 0;
        const dirent* entry = readdir(handle);
        if (!entry) {
            const int code = errno;
            if (code) failure(QString::fromLocal8Bit(std::strerror(code)));
            break;
        }
        const QString name = QFile::decodeName(entry->d_name);
        if (name != QStringLiteral(".") && name != QStringLiteral(".."))
            result.entries.append(QFileInfo(directory.filePath(name)));
    }
#endif
    if (stopped()) return result;
    std::stable_sort(result.entries.begin(), result.entries.end(), [](const QFileInfo& left, const QFileInfo& right) {
        if (left.isDir() != right.isDir()) return left.isDir();
        const int compared = left.fileName().compare(right.fileName(), Qt::CaseInsensitive);
        return compared ? compared < 0 : left.fileName() < right.fileName();
    });
    return result;
}

} }
