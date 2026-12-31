#include <libevt/evt.hpp>
#include <iostream>
int main(){
    libevt::Loop loop(EVT_VIRTUAL);
    loop.after(3,[](evt_loop* l,evt_id){std::cout<<"after at "<<evt_now(l)<<"ms\n";});
    int count=0;
    loop.every(2,[&](evt_loop* l,evt_id id){
        std::cout<<"tick "<<++count<<" at "<<evt_now(l)<<"ms\n";
        if(count==4)libevt::check(evt_cancel(l,id));
    });
    loop.advance(10);
}
