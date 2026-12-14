This algorithm is part of the Franta-Mally "Two-Level List" algorithm for event scheduling simulation. Please analyze it, sum it up, and give me the algorithm a more clear pseudo-code:

```fanta-mally-algorithm
When the time for a future event becomes
known, it is scheduled, and a time flow mechanism is
responsible for ensuring that it occurs at the scheduled
time. Languages designed to support discrete event
simulation maintain a record of future events in a data
structure whose elements are keyed by future event
times. We refer to the data structure as the event set
and to the elements it contains as event notices. In
contemporary simulation systems the physical data
structure is generally a circular linked list ordered by
event times. The scheduling of an event causes the
generation of an event notice containing a record of the
event time and event routine. The new notice is then
inserted into the event set. To maintain proper time
ordering the scheduling requires a scan of the notices in
the set to determine the proper insertion point for the
new notice. Since the computer time required to insert
a notice is directly proportional to the number of no-
tices scanned, the operation of scanning one notice
is usually taken as the basic unit for any complexity
analysis.
-----
du: number of intervals
dt: width of interval
current: points to first event notice
keycur: points to "key" whost sublist contains 'current'
icurrent: points to the element of the index list whose interval contains 'current'
lowerbound: lowerbound of interval containing 'current' (0 initially)
interval: sequential representation of the index list
nlim: maximum number of notices per sublist

begin
/*update current notice*/
evtime(current) ~-- evtime(current) + t; h ~-- evtime(current);
ff evtime(suc(current)) > h then return ;
/*update event set*/
p ~ current; delete(current);/*delete removes a node from a list*/
/*calculate pointer to index list*/
i ,--- [(t - lowerbound)/dt];
if i >- du then i ~-- du else i ~-- mod(icurrent + i, du);
p l ~ left(interval(i));
/*search secondary keys*/
while(evtime(p l) > t)p l ,,-- left(p l);
p l ~-- r i g h t ( p l ) ; / * p l points to key of proper sublist
/*search sublist*/
p2 ~-- sec(pl);
while(evtime(p2) > t)p2 ,,--pred(p2);
insert(p,p2); /*insert notice after p2*/
/*check balance*/
if number(p l) < nlim then number(p l) ~-- number(p l) + 1
else/*check for dummy on left*/
if dummy(left(p l)) then newkey(p l)
else adjust(p 1);
/*newkey generates a new secondary key, adjust
rebalances the sublists*/
/*update key lists*/
number(keycur) ~ number(keycur) - 1;
ifnumber(keycur) = 0 then ifdummy(keycur) thenmovedummy
else delete
(keycur)
/ * m o v e d u m m y moves dummy key(s)
and associate pointer to the end of the
interval range and adjusts lower-
bound*/
end/*hold*/
```