// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_MEMORY_MLIPWORKSPACEMANAGER_H
#define TADAH_MLIP_MEMORY_MLIPWORKSPACEMANAGER_H

#include <tadah/models/memory/models_workspace_manager.h>
#include <tadah/mlip/memory/imlip_workspace_manager.h>

#include <memory>

namespace tadah {
namespace mlip {
namespace memory {

/**
 * @class MLIPWorkspaceManager
 * @brief Implements the IMLIPWorkspaceManager interface to manage workspaces.
 *
 * Holds the DesignMatrix workspace it gave last and gives it again, to the
 * fits that follow one another. While a design matrix still holds that one,
 * or for another size, it lets it go and allocates a new one. A manager, and
 * the design matrices that use it, belong to one thread at a time.
 */
class MLIPWorkspaceManager : public tadah::models::memory::ModelsWorkspaceManager, public virtual IMLIPWorkspaceManager {

  public:
  /**
   * @brief Constructor.
   */
  MLIPWorkspaceManager();

  /**
   * @brief Destructor.
   *
   * A workspace that a design matrix still holds stays with it.
   */
  ~MLIPWorkspaceManager() override;

  /**
   * @brief Get a DesignMatrix workspace.
   *
   * @param m Number of rows in the matrix.
   * @param n Number of columns in the matrix.
   * @param wcopy Keep the copy of Phi and T without the row factors.
   * @return The allocated DesignMatrixWorkspace.
   */
  std::shared_ptr<DesignMatrixWorkspace> getDesignMatrixWorkspace(size_t m, size_t n, bool wcopy) override;

  /**
   * @brief Let a DesignMatrix workspace go: it is freed once no design
   * matrix holds it.
   *
   * @param workspace The workspace; one that the manager does not hold is
   *        left as it is.
   */
  void releaseDesignMatrixWorkspace(DesignMatrixWorkspace *workspace) override;

private:
  std::shared_ptr<DesignMatrixWorkspace> designMatrixWorkspace_; ///< The one given last.
};

} // namespace memory
} // namespace mlip
} // namespace tadah

#endif
