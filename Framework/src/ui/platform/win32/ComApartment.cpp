#include "ui/ComApartment.h"

#include <combaseapi.h>

namespace ui
{

ComApartment::ComApartment(ComApartmentModel model) noexcept
{
    const DWORD flags = model == ComApartmentModel::SingleThreaded
                            ? COINIT_APARTMENTTHREADED
                            : COINIT_MULTITHREADED;
    const HRESULT result = CoInitializeEx(nullptr, flags | COINIT_DISABLE_OLE1DDE);
    m_ready = SUCCEEDED(result) || result == RPC_E_CHANGED_MODE;
    m_release = SUCCEEDED(result);
}

ComApartment::~ComApartment()
{
    if (m_release)
    {
        CoUninitialize();
    }
}

} // namespace ui
