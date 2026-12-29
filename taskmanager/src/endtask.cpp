// SPDX-FileCopyrightText: 2026 Raye Linux
// SPDX-License-Identifier: GPL-3.0-or-later

#include "endtask.h"
#include "proctable.h"

#include <QFile>

#include <cerrno>
#include <csignal>
#include <sys/syscall.h>
#include <unistd.h>

namespace Raye::TaskManager
{

EndTaskStep nextEndTaskStep(const EndTaskRequest &request, qint64 graceMs)
{
    if (!request.asked.isValid()) {
        return EndTaskStep::Gone;
    }
    // the number is free, or it has been handed to something else since
    // the row was drawn: either way there is nothing of ours to end
    if (!request.current.sameAs(request.asked)) {
        return EndTaskStep::Gone;
    }
    // a zombie has already run its course; it stays in the table until
    // its parent collects it, and no signal can hurry that along
    if (request.currentState == 'Z') {
        return EndTaskStep::Gone;
    }
    if (!request.termSent) {
        return EndTaskStep::Terminate;
    }
    if (request.userInsisted) {
        return EndTaskStep::Force;
    }
    if (request.msSinceTerm < graceMs) {
        return EndTaskStep::Wait;
    }
    return EndTaskStep::OfferForce;
}

ProcIdentity readIdentity(int pid, const QString &procRoot)
{
    ProcIdentity out;
    if (pid <= 0) {
        return out;
    }
    QFile file(procRoot + QStringLiteral("/%1/stat").arg(pid));
    if (!file.open(QIODevice::ReadOnly)) {
        return out;
    }
    const ProcStat stat = parseProcStat(file.readAll());
    if (!stat.valid || stat.pid != pid) {
        return out;
    }
    out.pid = stat.pid;
    out.startTime = stat.startTime;
    return out;
}

SignalOutcome sendSignalToIdentity(const ProcIdentity &identity, int signalNumber, const QString &procRoot)
{
    if (!identity.isValid()) {
        return SignalOutcome::Refused;
    }

#if defined(SYS_pidfd_open) && defined(SYS_pidfd_send_signal)
    // A check followed by kill(pid) is still racy: the process can exit and
    // the kernel can reuse its PID between those calls. Open a pidfd first,
    // then verify that it refers to the requested start time. Even if that
    // process exits after the check, pidfd_send_signal cannot target its
    // replacement.
    const int pidfd = int(::syscall(SYS_pidfd_open, identity.pid, 0));
    if (pidfd < 0) {
        return errno == ESRCH ? SignalOutcome::Refused : SignalOutcome::Failed;
    }
    if (!readIdentity(identity.pid, procRoot).sameAs(identity)) {
        ::close(pidfd);
        return SignalOutcome::Refused;
    }

    const long result = ::syscall(SYS_pidfd_send_signal, pidfd, signalNumber, nullptr, 0);
    const int signalError = errno;
    ::close(pidfd);
    if (result == 0) {
        return SignalOutcome::Sent;
    }
    return signalError == ESRCH ? SignalOutcome::Refused : SignalOutcome::Failed;
#else
    Q_UNUSED(signalNumber)
    Q_UNUSED(procRoot)
    return SignalOutcome::Failed;
#endif
}

QStringList reniceAsRoot(const ProcIdentity &identity, int nice, const QString &renice)
{
    // fields after the name start at 3, so the start time (22) is ${20}
    static const QString script = QStringLiteral(
        "pid=$1 start=$2 nice=$3 renice=$4; s=$(cat /proc/$pid/stat 2>/dev/null) || exit 3; set -- ${s##*) }; "
        "[ \"${20}\" = \"$start\" ] || exit 3; exec \"$renice\" -n \"$nice\" -p \"$pid\"");
    return {QStringLiteral("/bin/sh"), QStringLiteral("-c"), script, QStringLiteral("sh"), QString::number(identity.pid),
            QString::number(identity.startTime), QString::number(nice), renice};
}

} // namespace Raye::TaskManager
