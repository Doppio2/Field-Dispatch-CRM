#pragma once

#include "storage.h"

namespace dispatch
{
inline QString
job_status_label(Job_Status status)
{
    switch(status)
    {
        case Job_Status::pending:
        {
            return QStringLiteral("Новая");
        }
        case Job_Status::in_progress:
        {
            return QStringLiteral("В работе");
        }
        case Job_Status::done:
        {
            return QStringLiteral("Выполнена");
        }
    }

    return {};
}
}
