// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/memory/design_matrix_workspace.h>
namespace tadah {
namespace mlip {
namespace memory {

MLIPWorkspaceManager::MLIPWorkspaceManager() = default;

MLIPWorkspaceManager::~MLIPWorkspaceManager() = default;

std::shared_ptr<DesignMatrixWorkspace> MLIPWorkspaceManager::getDesignMatrixWorkspace(size_t m, size_t n, bool wcopy) {
    // use_count() > 1: a design matrix still reads its rows there.
    if (!designMatrixWorkspace_ || designMatrixWorkspace_.use_count() > 1 ||
        !designMatrixWorkspace_->isSufficient(m, n, wcopy)) {
        releaseDesignMatrixWorkspace(designMatrixWorkspace_.get());
        designMatrixWorkspace_ = std::make_shared<DesignMatrixWorkspace>(wcopy);
    }
    designMatrixWorkspace_->allocate(m, n);
    return designMatrixWorkspace_;
}

void MLIPWorkspaceManager::releaseDesignMatrixWorkspace(DesignMatrixWorkspace* workspace) {
    if (designMatrixWorkspace_.get() == workspace) designMatrixWorkspace_.reset();
}

} // namespace memory
} // namespace mlip
} // namespace tadah
