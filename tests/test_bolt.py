import unittest
import chip
from computer import Central
from test_bluetooth import OUT, steps, seconds

class Bolt(unittest.TestCase):
    def test_trial(self):
        m = chip.boot(OUT/'trial', peer=Central())
        m.connect()
        m.req(0x21,9,0x200,2,32,bytes([7,0,0x4c,0x84]).ljust(32,b'\0'))
        steps(m,3000)
        self.assertTrue(m.peer.adverts)
        self.assertEqual(m.peer.adverts[0][1],4)
        seconds(m,151)
        self.assertEqual((m.state, bytes(m.flash.sector[496:504])), ('reset', chip.MARK))

    def test_independent_bonds(self):
        from computer import play
        from test_bluetooth import text
        m=chip.boot(OUT,cable=False,lever='bt',peer=Central())
        async def story(desk):
            dev=await desk.computer()
            first=await desk.pair(dev)
            await desk.slot(4)
            bolt=await desk.pair(dev)
            self.assertNotEqual(bolt.address,first.address)
            for slot,peer in ((1,first),(4,bolt)):
                await desk.slot(slot)
                again=await desk.again(dev,peer)
                await desk.tap((3,4))
                self.assertEqual([k[1] for k in again.keys if k[1]] if slot==4 else text(again.keys),[9])
            await desk.slot(4,2300)
            self.assertNotEqual(await desk.find(dev),bolt.address)
            await desk.slot(1)
            await desk.again(dev,first)
        play(m,story)

    def test_return_to_usb(self):
        m=chip.boot(OUT,peer=Central())
        m.connect()
        m.req(0x21,9,0x200,2,32,bytes([7,0,0x4c,0x84]).ljust(32,b'\0'))
        steps(m,3000)
        self.assertEqual(m.peer.adverts[0][1],4)
        seconds(m,62)
        self.assertEqual(m.state,'reset')
        self.assertNotEqual(bytes(m.flash.sector[496:504]),chip.MARK)

    def test_service_discovery(self):
        from bumble.core import UUID
        from bumble.device import Peer
        from bumble.att import ATT_Error
        from computer import play
        m=chip.boot(OUT,cable=False,lever='bt',peer=Central())
        async def story(desk):
            dev=await desk.computer()
            await desk.slot(4)
            conn=await dev.connect(await desk.find(dev),timeout=20)
            peer=Peer(conn)
            for mtu in (23,65):
                if mtu!=23:
                    self.assertEqual(await peer.request_mtu(mtu),mtu)
                services=await peer.gatt_client.discover_service(UUID.from_16_bits(0xfd72))
                self.assertEqual(len(services),1)
                chars=await peer.gatt_client.discover_characteristics([],services[0])
                self.assertEqual(services[0].end_group_handle,chars[-1].handle)
                self.assertEqual([int(c.properties) for c in chars],[2,2,8,2,2,8])
                self.assertEqual(await chars[0].read_value(),bytes([16,1]))
                with self.assertRaises(ATT_Error):
                    await chars[2].write_value(b'\x01',with_response=True)
                self.assertEqual([c.uuid for c in chars],[
                    UUID(f'FD72000{i}-0000-1000-8000-011F2000046D') for i in range(1,7)])
        play(m,story)

    def test_enrollment_security_request_received_by_central(self):
        """Exercise the USB enrollment path with a simulated, consenting BLE central."""
        import asyncio
        from bumble.att import ATT_Error
        from bumble.core import UUID
        from bumble.device import Peer
        from computer import play, REPORT
        from test_bluetooth import text

        m = chip.boot(OUT, peer=Central())
        m.connect()
        m.req(0x21, 9, 0x200, 2, 32, bytes([7, 0, 0x4c, 0x84]).ljust(32, b'\0'))

        async def story(desk):
            dev = await desk.computer()
            conn = await dev.connect(await desk.find(dev), timeout=20)
            requests = []
            conn.on(conn.EVENT_SECURITY_REQUEST, requests.append)
            peer = Peer(conn)
            client = peer.gatt_client
            services = await client.discover_service(UUID.from_16_bits(0xfd72))
            self.assertEqual(len(services), 1)
            chars = await client.discover_characteristics([], services[0])
            self.assertEqual(len(chars), 6)
            self.assertEqual(requests, [])
            with self.assertRaises(ATT_Error):
                await chars[2].write_value(bytes([1]),with_response=True)
            for i,expected in [(0,bytes([16,1])),(1,bytes([1])),(3,bytes([1,0])),(4,b"FL84")]:
                self.assertEqual(await chars[i].read_value(),expected)
            with self.assertRaises(ATT_Error):
                await chars[5].write_value(bytes(4),with_response=True)
            with self.assertRaises(ATT_Error):
                await chars[2].write_value(bytes([2]),with_response=True)
            self.assertEqual(requests,[])
            await chars[2].write_value(bytes([1]),with_response=True)
            await desk.ticks(300)
            self.assertEqual(requests, [0x0d])
            # This decision belongs to our simulated central, not to the Bolt receiver.
            await asyncio.wait_for(conn.pair(), 30)
            self.assertTrue(conn.encryption)
            self.assertEqual(await chars[0].read_value(),bytes([16,1]))
            await chars[2].write_value(bytes([0]),with_response=True)
            await chars[5].write_value(bytes(4),with_response=True)
            with self.assertRaises(ATT_Error):
                await chars[5].write_value(bytes(3),with_response=True)
            hid = await client.discover_service(UUID.from_16_bits(0x1812))
            reports = await client.discover_characteristics([UUID.from_16_bits(REPORT)], hid[0])
            keys = []
            await peer.subscribe(reports[0], keys.append)
            await desk.ticks(300)
            keys.clear()
            await desk.tap((3,4))
            self.assertEqual([k[1] for k in keys if k[1]], [9])
            self.assertEqual({len(k) for k in keys}, {7})
            self.assertEqual(requests, [0x0d])

        play(m, story)

    def test_formats_and_identity(self):
        """What the real receiver compares and expects, see README."""
        from bumble.core import UUID
        from computer import play
        m=chip.boot(OUT,cable=False,lever='bt',peer=Central())
        async def story(desk):
            dev=await desk.computer()
            await desk.slot(4)
            bolt=await desk.pair(dev)
            read=lambda n: [c for c in bolt.chars if c.uuid==UUID.from_16_bits(n)]
            pnp=await read(0x2a50)[0].read_value()
            fd=[c for c in bolt.chars if str(c.uuid).upper().startswith('FD72000')]
            self.assertEqual(len(fd),6)
            self.assertEqual(pnp[3:5],bytes([0x84,0x46]))
            self.assertEqual(await fd[3].read_value(),bytes([1,0]))
            self.assertIn(bytes([16,1,1])+pnp[3:5]+bytes([1,1,0]),(OUT/'flow84.elf').read_bytes())     # advertised
            ids=[]
            for r in bolt.reports:
                for d in await r.discover_descriptors():
                    if d.type==UUID.from_16_bits(0x2908): ids.append(bytes(await d.read_value()))
            self.assertEqual(ids,[b'\1\1',b'\1\2',b'\3\1',b'\4\1',b'\x11\1',b'\x11\2'])
            self.assertEqual(read(0x2a05)[0].properties,0x20)
            self.assertEqual([len(await bolt.reports[i].read_value()) for i in (0,2,3,4)],[7,4,1,19])
            hid=await read(0x2a4b)[0].read_value()
            self.assertEqual([hid[i+1] for i in range(len(hid)) if hid[i]==0x85 and hid[i+1] in (1,3,4,17)],[1,3,4,17])
        play(m,story)

    def test_receiver_called_by_name(self):
        """A receiver that accepts only directed advertising finds the keyboard again."""
        from computer import play
        m=chip.boot(OUT,cable=False,lever='bt',peer=Central())
        async def story(desk):
            dev=await desk.computer()
            await desk.slot(4)
            self.assertFalse(desk.air.directed)
            bolt=await desk.pair(dev)
            await bolt.c.disconnect()
            await desk.ticks(500)
            kind,body=desk.air.directed[-1]
            self.assertEqual((kind,body[6:]),(1,bytes(dev.random_address)))
            self.assertGreater(len(desk.air.adverts),3)
            desk.air.called=True
            again=await desk.again(dev,bolt)
            await desk.tap((3,4))
            self.assertEqual([k[1] for k in again.keys if k[1]],[9])
        play(m,story)

    def test_old_record_gets_a_new_address(self):
        """The bond of the first image had other report formats: forgotten, the other slots stay."""
        import struct
        from computer import play
        from test_bluetooth import text
        m=chip.boot(OUT,cable=False,lever='bt',peer=Central())
        kept={}
        async def story(desk):
            dev=await desk.computer()
            kept['mac']=await desk.pair(dev)
            await desk.slot(4)
            kept['bolt']=await desk.pair(dev)
            await desk.ticks(300)
        play(m,story)
        store=bytearray(m.store())
        new,old=(struct.pack('<I',v) for v in (0x32544c42,0x31544c42))
        self.assertGreater(store.count(new),0)
        m=chip.boot(OUT,cable=False,lever='bt',peer=Central(),store=bytes(store.replace(new,old)))
        async def after(desk):
            dev=await desk.computer()
            self.assertEqual(str(await desk.find(dev)),str(kept['mac'].address))      # slot 1 again
            await desk.slot(4)
            self.assertNotIn(str(await desk.find(dev)),(str(kept['bolt'].address),str(kept['mac'].address)))
        play(m,after)

    def test_new_time_anywhere_in_a_long_window(self):
        """The receiver moves a keyboard beside a busy mouse: a window almost as long as the interval."""
        from computer import play
        for shift in (1,9,15,19,20):
            m=chip.boot(OUT,cable=False,lever='bt',peer=Central())
            async def story(desk):
                dev=await desk.computer()
                await desk.slot(4)
                bolt=await desk.pair(dev)
                desk.air.update(6,0,198)
                await desk.ticks(600)
                desk.air.update(6,66,198,window=5,offset=0,shift=shift)
                await desk.ticks(1500)
                bolt.keys.clear()
                await desk.tap((3,4))
                self.assertEqual([k[1] for k in bolt.keys if k[1]],[9],shift)
            play(m,story)

    def test_battery_by_hidpp(self):
        """The questions of OpenLogi: version, where is the battery, how full is it. And the name."""
        from computer import play
        m=chip.boot(OUT,cable=False,lever='bt',peer=Central())
        async def story(desk):
            dev=await desk.computer()
            await desk.slot(4)
            bolt=await desk.pair(dev)
            got=[]
            await bolt.peer.subscribe(bolt.reports[4],got.append)
            await desk.ticks(1500)
            async def ask(*q,ack=True):
                got.clear()
                await bolt.reports[5].write_value(bytes([3,*q]).ljust(19,b'\0'),with_response=ack)
                for _ in range(40):
                    if got: break
                    await desk.ticks(10)
                self.assertEqual((len(got),len(got[0]),got[0][0]),(1,19,3))
                return got[0][1:]
            self.assertEqual((await ask(0,0x1a,0,0,0x5a))[:5],bytes([0,0x1a,4,5,0x5a]))
            r=await ask(0,0x0a,0x10,4,ack=False)
            battery=r[2]
            self.assertEqual(battery,4)
            self.assertEqual((await ask(0,0x0a,0x20,0x11))[2],0)                    # not here
            self.assertEqual((await ask(battery,0x0a))[2:4],bytes([15,3]))
            r=await ask(battery,0x1a)
            percent=int.from_bytes(m.u.mem_read(m.sym['percent'],1),'little')
            self.assertLessEqual(percent,100)
            self.assertEqual((r[2],r[4]),(percent,0))
            self.assertEqual((await ask(1,0x0a))[2],5)
            self.assertEqual((await ask(1,0x1a,3))[2:4],bytes([0,5]))
            self.assertEqual((await ask(3,0x0a))[2],11)
            self.assertEqual((await ask(3,0x1a))[2:],b'Flow84 Vial'.ljust(16,b'\0'))
            r=await ask(5,0x0a,1)                                                   # our own: interval and latency
            self.assertEqual(int.from_bytes(r[6:8],'little'),24)
            self.assertEqual((await ask(9,0x0a))[:4],bytes([0xff,9,0x0a,6]))
            self.assertEqual((await ask(4,0x7a))[:4],bytes([0xff,4,0x7a,7]))
            m.cable=True                                                            # charging is news
            got.clear()
            await desk.ticks(400)
            self.assertEqual([(g[1],g[2],g[5]) for g in got],[(4,0,3)])        # full, as the charger of the model says
            bolt.keys.clear()
            await desk.tap((3,4))
            self.assertEqual([k[1] for k in bolt.keys if k[1]],[9])
        play(m,story)

    def test_an_old_bond_hears_of_new_services(self):
        from computer import play
        from bumble.core import UUID
        m=chip.boot(OUT,cable=False,lever='bt',peer=Central())
        async def story(desk):
            dev=await desk.computer()
            await desk.slot(4)
            bolt=await desk.pair(dev)
            await bolt.c.disconnect()
            await desk.ticks(300)
            at=m.sym['memory']
            ram=bytes(m.u.mem_read(at,512))
            layout=at+ram.index((0x32544c42).to_bytes(4,'little'))+23
            self.assertEqual(bytes(m.u.mem_read(layout,1)),b'\1')
            m.u.mem_write(layout,b'\0')
            handle=[c for c in bolt.chars if c.uuid==UUID.from_16_bits(0x2a05)][0].handle
            heard=[]
            desk_connect=dev.connect
            async def connect(*a,**k):
                c=await desk_connect(*a,**k)
                c.gatt_client.indication_subscribers[handle]={heard.append}
                return c
            dev.connect=connect
            await desk.again(dev,bolt)
            await desk.ticks(400)
            self.assertEqual(heard,[bytes([1,0,255,255])])
            self.assertEqual(bytes(m.u.mem_read(layout,1)),b'\1')
        play(m,story)

    def test_a_new_time_that_came_while_it_rested(self):
        """The time moves, the message about it arrives afterwards. The connection has to live on."""
        import struct
        from computer import play
        for shift in (2,11,18,20,22,23):
            m=chip.boot(OUT,cable=False,lever='bt',peer=Central())
            async def story(desk):
                dev=await desk.computer()
                await desk.slot(4)
                bolt=await desk.pair(dev)
                desk.air.update(6,66,198)
                await desk.ticks(2500)
                air=desk.air
                air.moved=True
                at=air.n+2&0xffff
                def jump():
                    air.due+=shift
                    air.queue.insert(0,(3,struct.pack('<BBHHHHH',0,5,0,6,66,198,at)))
                air.changes[at]=[jump]
                await desk.ticks(1200)
                bolt.keys.clear()
                await desk.tap((3,4))
                self.assertEqual([k[1] for k in bolt.keys if k[1]],[9],shift)
                self.assertTrue(desk.get('link'))
            play(m,story)
