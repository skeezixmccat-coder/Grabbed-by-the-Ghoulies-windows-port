// Isolated fixture; not compiled on stage-only assignment.
#include "../runtime/pacing_trace.hpp"
#include <cassert>
int main() {
    pace::Samples<int,3> s;
    assert(s.Published()==0);
    s.Add(1);s.Add(2);s.Add(3);s.Add(4);
    assert(s.Published()==3 && s.overflow.load()==1 && s.rows[0]==1 && s.rows[2]==3);
    assert(!pace::Arm(100));
    pace::enabled=true;
    pace::frequency=10;
    assert(pace::Arm(100) && !pace::Arm(200));
    assert(!pace::InWindow(99) && pace::InWindow(100) && pace::InWindow(700) && !pace::InWindow(701));
    pace::finished.store(true);
    assert(!pace::InWindow(699));
}
