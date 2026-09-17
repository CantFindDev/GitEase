#pragma once

#include "core/errors/UserFacingError.h"
#include "core/service/GitOperation.h"

#include <QObject>

#include <memory>

namespace gitease::test {

// Records how an operation ended; the handle itself is deleted soon after finished().
struct Outcome {
    bool finished = false;
    core::GitOperation::State state = core::GitOperation::State::Pending;
    core::UserFacingError error;

    bool succeeded() const { return state == core::GitOperation::State::Succeeded; }
};

inline std::shared_ptr<Outcome> track(core::GitOperation *operation)
{
    auto outcome = std::make_shared<Outcome>();
    QObject::connect(operation, &core::GitOperation::finished, operation, [outcome, operation] {
        outcome->finished = true;
        outcome->state = operation->state();
        outcome->error = operation->error();
    });
    return outcome;
}

} // namespace gitease::test
