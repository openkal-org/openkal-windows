// An endpoint that is taken, one that nothing listens at and one this machine
// does not have are three answers, for a connection and for a datagram alike.
//
// They are what a caller acts upon: a server tries the next port, a client tries
// again or says that nothing is there. The C library above gives them their
// names (EADDRINUSE, ECONNREFUSED, EADDRNOTAVAIL), and the implementations for
// Linux and macOS reported each as a failure of the medium (openkal-musl#10).
#include <cstring>
import openkal.types;
import openkal.conn;
import openkal.datagram;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {

kal_endpoint v4(unsigned char a, unsigned char b, unsigned char c, unsigned char d, kal_u32 port) {
    kal_endpoint e{};
    e.addr[0] = a; e.addr[1] = b; e.addr[2] = c; e.addr[3] = d;
    e.addr_len = 4;
    e.port = port;
    return e;
}

}  // namespace

UTest an_endpoint_that_is_taken_is_said_to_be{"an_endpoint_that_is_taken_is_said_to_be", [] {
    const auto first = kal::conn::listen(kal::conn::stream, kal::conn::at(v4(127, 0, 0, 1, 0)));
    expect(fatal(first.e == kal_ok)) << "a listener on the loopback address";
    const auto at = kal::conn::local(first.l);
    expect(fatal(at.e == kal_ok && at.ep.port != 0));

    const auto second = kal::conn::listen(kal::conn::stream, kal::conn::at(at.ep));
    expect(second.e == kal_err_exists) << "a second listener at its port: " << second.e;

    kal::conn::close(first.l);
    // The system may give the port to another program the moment it is free, and one that listens answers: another
    // port is asked then.
    int refused = kal_ok;
    for (int i = 0; i < 16 && refused == kal_ok; ++i) {
        const auto one = kal::conn::listen(kal::conn::stream, kal::conn::at(v4(127, 0, 0, 1, 0)));
        const auto gone = kal::conn::local(one.l);
        kal::conn::close(one.l);
        const auto answer = kal::conn::open(kal::conn::stream, kal::conn::at(gone.ep));
        refused = answer.e;
        if (refused == kal_ok) kal::conn::close(answer.c);
    }
    expect(refused == kal_err_not_found) << "a connection to a port nothing listens at any more: " << refused;

    // 203.0.113.0/24 is kept for documentation: no machine has an address of it.
    const auto elsewhere = kal::conn::listen(kal::conn::stream, kal::conn::at(v4(203, 0, 113, 7, 0)));
    expect(elsewhere.e == kal_err_invalid) << "a listener at another machine's address: " << elsewhere.e;
}};

UTest a_datagram_endpoint_that_is_taken_is_said_to_be{"a_datagram_endpoint_that_is_taken_is_said_to_be", [] {
    const auto first = kal::datagram::open(v4(127, 0, 0, 1, 0));
    expect(fatal(first.e == kal_ok)) << "a datagram endpoint on the loopback address";
    const auto at = kal::datagram::local(first.d);
    expect(fatal(at.e == kal_ok && at.ep.port != 0));

    const auto second = kal::datagram::open(at.ep);
    expect(second.e == kal_err_exists) << "a second one at its port: " << second.e;
    kal::datagram::close(first.d);

    const auto elsewhere = kal::datagram::open(v4(203, 0, 113, 7, 0));
    expect(elsewhere.e == kal_err_invalid) << "one at another machine's address: " << elsewhere.e;
}};
