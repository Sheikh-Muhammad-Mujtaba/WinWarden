#pragma once
// Docker CLI access for the Docker section of Storage & caches (owner-approved
// 2026-12-11). Only the Docker Desktop CLI in Program Files is run, by absolute path,
// without a shell, with argument lists built by core/docker_cleanup. Listing is
// read-only; removal runs only for items the user confirmed.
#include "core/docker_cleanup.hpp"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

namespace zeroday {

struct DockerRun {
    bool started = false;
    bool timedOut = false;
    int exitCode = -1;
    QByteArray output;  // standard output
    QString error;      // standard error, trimmed
};

// Runs the Docker CLI with `arguments`. Tests inject a fake.
using DockerRunner = std::function<DockerRun(const QStringList& arguments, int timeoutMs)>;

// %ProgramFiles%\Docker\Docker\resources\bin\docker.exe from the known folder (not from
// an environment variable), or empty when Docker Desktop is not installed.
QString dockerExecutable();
// A runner for `executable` (QProcess, no shell, no console window).
DockerRunner processDockerRunner(const QString& executable);

enum class DockerState { not_installed, not_running, ready, failed };

struct DockerInventory {
    DockerState state = DockerState::not_installed;
    QString message;       // why it is not ready, in plain words
    QString serverVersion;
    QList<docker::Item> items;
    QStringList gaps;      // lists that could not be read; sizes are then incomplete
};

// Lists containers, images, volumes and unused build cache (read-only).
DockerInventory readDockerInventory(const DockerRunner& run);

// Parsers, exposed for tests. JSON inputs are Docker's one-object-per-line output.
QList<docker::Item> parseDockerContainers(const QByteArray& jsonLines);
QList<docker::Item> parseDockerImages(const QByteArray& jsonLines, const QList<docker::Item>& containers);
QList<docker::Item> parseDockerVolumes(const QByteArray& volumeLines, const QByteArray& verboseDf);
std::optional<docker::Item> parseDockerBuildCache(const QByteArray& dfJsonLines);

} // namespace zeroday
