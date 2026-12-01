#pragma once

namespace ui
{

enum class ComApartmentModel
{
    SingleThreaded,
    MultiThreaded,
};

class ComApartment final
{
public:
    explicit ComApartment(ComApartmentModel model) noexcept;
    ~ComApartment();

    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

    bool IsReady() const noexcept { return m_ready; }

private:
    bool m_ready = false;
    bool m_release = false;
};

} // namespace ui
