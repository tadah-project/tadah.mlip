// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_MEMORY_IMLIPWORKSPACEMANAGER_H
#define TADAH_MLIP_MEMORY_IMLIPWORKSPACEMANAGER_H

#include <tadah/models/memory/imodels_workspace_manager.h>
#include <tadah/core/core_types.h>

#include <memory>

namespace tadah {
namespace mlip {
namespace memory {

class DesignMatrixWorkspace; ///< Forward declaration of DesignMatrixWorkspace

/**
 * @interface IMLIPWorkspaceManager
 * @brief Interface for managing workspaces specific to the MLIP module.
 *
 * Extends the IModelsWorkspaceManager interface and provides methods for
 * obtaining and releasing DesignMatrix workspace.
 */
class IMLIPWorkspaceManager : public virtual tadah::models::memory::IModelsWorkspaceManager {
public:
    /**
     * @brief Virtual destructor.
     */
    virtual ~IMLIPWorkspaceManager();

    /**
     * @brief Get a DesignMatrix workspace suitable for the given problem size.
     *
     * The caller shares it with the manager, which gives it to no other
     * caller while this one holds it.
     *
     * @param m Number of rows in the matrix.
     * @param n Number of columns in the matrix.
     * @param wcopy Keep copy of Phi and T for weighted design matrix and target vector.
     * @return The allocated DesignMatrixWorkspace.
     */
    virtual std::shared_ptr<DesignMatrixWorkspace> getDesignMatrixWorkspace(size_t m, size_t n, bool wcopy) = 0;

    /**
     * @brief Let a DesignMatrix workspace go: it is freed once no caller
     * holds it.
     *
     * @param workspace The workspace; one that the manager does not hold is
     *        left as it is.
     */
    virtual void releaseDesignMatrixWorkspace(DesignMatrixWorkspace* workspace) = 0;

};

} // namespace memory
} // namespace mlip
} // namespace tadah

#endif // TADAH_MLIP_MEMORY_IMLIPWORKSPACEMANAGER_H
