#include <editor/documents/material/material_document.h>
#include <core/assets/asset_store.h>
#include <core/base/error.h>
#include <core/rendering/renderer.h>
#include <editor/documents/material/material_details_panel.h>

namespace hh {

Error MaterialDocument::create(EditorContext& ctx)
{
    using enum Error;
    if (!_resolve_path(ctx)) return FAILED;
    if (material.load(path) != OK || material.guid != guid) {
        log_write("Material: failed to load '%s'.", path.string().c_str());
        return FAILED;
    }
    saved = material;
    _refresh_title();

    _create_layout();
    viewport.allow_grid = false;
    layout.add_panel<MaterialDetailsPanel>()->tab = this;
    return OK;
}

void MaterialDocument::destroy(EditorContext& ctx)
{
    if (ctx.store && dirty()) ctx.store->material_set(saved);
    AssetDocument::destroy(ctx);
}

Error MaterialDocument::save(EditorContext& ctx)
{
    (void)ctx;
    if (material.save(path) != Error::OK) {
        log_write("Material: failed to save '%s'.", path.string().c_str());
        return Error::FAILED;
    }
    saved = material;
    return Error::OK;
}

}
