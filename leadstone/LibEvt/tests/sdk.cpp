#include <libevt/evt.hpp>
#include <iostream>
#include <vector>
#include <thread>
#include <stdexcept>
using namespace libevt;
void ensure(bool ok){if(!ok)throw std::runtime_error("SDK check");}
int main(){
    Loop virtual_loop(EVT_VIRTUAL);
    Channel<std::unique_ptr<int>> channel(2);
    ensure(channel.send(std::make_unique<int>(1))==0);
    ensure(channel.send(std::make_unique<int>(2))==0);
    ensure(channel.send(std::make_unique<int>(3))==EVT_ELIMIT);
    channel.close();ensure(channel.send(std::make_unique<int>(4))==EVT_ECLOSED);
    ensure(**channel.receive()==1);ensure(**channel.receive()==2);ensure(!channel.receive());
    std::vector<int> seen;
    {
        Mailbox<int> mailbox(virtual_loop,80,[&](int n){seen.push_back(n);});
        for(int i=0;i<80;i++)ensure(mailbox.send(i)==0);
        ensure(mailbox.send(80)==EVT_ELIMIT);
        virtual_loop.run();ensure(seen.size()==80&&mailbox.failure()==0);
        for(int i=0;i<80;i++)ensure(seen[i]==i);
        mailbox.close();ensure(mailbox.send(9)==EVT_ECLOSED);
    }
    int count=0;
    virtual_loop.every(3,[&](evt_loop* l,evt_id id){if(++count==2)check(evt_cancel(l,id));});
    virtual_loop.advance(10);ensure(count==2);
    virtual_loop.close();
    Loop live(EVT_NATIVE);
    int status=99;
    live.work([]{},[&](int s){status=s;});live.run();ensure(status==0);
    std::cout<<"C++ RAII SDK, bounded channels and actor mailboxes passed\n";
}
