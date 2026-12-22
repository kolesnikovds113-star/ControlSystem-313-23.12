import importlib.util
import pathlib
import tempfile
import unittest
from unittest.mock import patch

spec=importlib.util.spec_from_file_location('tune',pathlib.Path(__file__).resolve().parents[1]/'tools/tune.py')
t=importlib.util.module_from_spec(spec);spec.loader.exec_module(t)

class TuneTests(unittest.TestCase):
    def test_parse_igb(self):
        self.assertEqual(t.coalesce('Adaptive RX: n/a TX: n/a\nrx-usecs: 3\ntx-usecs: 0\nrx-usecs-irq: n/a\n'),{'rx-usecs':'3','tx-usecs':'0'})
    def test_parse_adaptive(self):
        self.assertEqual(t.coalesce('Adaptive RX: on TX: off\n rx-usecs: 12\n tx-usecs: 16\n'),{'rx-usecs':'12','tx-usecs':'16','adaptive-rx':'on','adaptive-tx':'off'})
    def test_parse_unsupported(self):
        self.assertEqual(t.coalesce('rx-usecs: n/a\ntx-usecs: n/a\n'),{})
    def test_saved_snapshot_exclusive(self):
        with tempfile.TemporaryDirectory() as d:
            p=pathlib.Path(d)/'state.json';t.save(p,{'x':1})
            with self.assertRaises(FileExistsError):t.save(p,{'x':2})
            self.assertIn('1',p.read_text())
    def test_apply_and_restore(self):
        with tempfile.TemporaryDirectory() as d:
            gov=pathlib.Path(d)/'governor';gov.write_text('powersave\n')
            old={'rx-usecs':'3','tx-usecs':'3'}; actual=dict(old)
            state={'iface':'eth-test','mac':'aa','coalesce':old,'governor':{'path':str(gov),'value':'powersave'}}
            def set_values(iface,values):actual.update(values);return True
            with patch.object(t,'set_coalesce',side_effect=set_values),patch.object(t,'current_coalesce',side_effect=lambda x:dict(actual)):
                t.apply(state);self.assertEqual(actual,{'rx-usecs':'0','tx-usecs':'0'});self.assertEqual(gov.read_text().strip(),'performance')
                # Patch only the address check, not governor IO.
                orig=pathlib.Path.read_text
                def read(p,*a,**kw):return 'aa' if str(p).endswith('/eth-test/address') else orig(p,*a,**kw)
                with patch.object(pathlib.Path,'read_text',read):self.assertTrue(t.restore(state))
                self.assertEqual(actual,old);self.assertEqual(gov.read_text().strip(),'powersave')
    def test_restore_failure(self):
        state={'iface':'eth-test','mac':'aa','coalesce':{'rx-usecs':'3'},'governor':None}
        with patch.object(pathlib.Path,'read_text',return_value='other'):
            self.assertFalse(t.restore(state))
    def test_reject_silent_set_failure(self):
        from types import SimpleNamespace
        with patch.object(t,'command',return_value=SimpleNamespace(returncode=0,stdout='')),patch.object(t,'current_coalesce',return_value={'rx-usecs':'3'}):
            self.assertFalse(t.set_coalesce('eth-test',{'rx-usecs':'0'}))

    def test_lpi_parse(self):
        from types import SimpleNamespace
        with patch.object(t,'command',return_value=SimpleNamespace(returncode=0,stdout='EEE status: enabled - active\nTx LPI: 17 (us)\n')):
            self.assertEqual(t.eee_state('eth-test'),{'enabled':True,'tx_lpi':True,'timer':17})
    def test_lpi_disabled(self):
        from types import SimpleNamespace
        with patch.object(t,'command',return_value=SimpleNamespace(returncode=0,stdout='EEE status: enabled - inactive\nTx LPI: disabled\n')):
            self.assertEqual(t.eee_state('eth-test'),{'enabled':True,'tx_lpi':False,'timer':None})
    def test_lpi_restore(self):
        original={'enabled':True,'tx_lpi':True,'timer':17};current=dict(original)
        state={'iface':'eth-test','mac':'aa','speed':'1000','coalesce':{},'governor':None,'eee':original}
        def setter(iface,enabled,timer=None):
            current.update(tx_lpi=enabled,timer=timer);return True
        with patch.object(t,'eee_state',side_effect=lambda x:dict(current)),patch.object(t,'set_lpi',side_effect=setter),patch.object(t,'wait_link',return_value=True),patch.object(pathlib.Path,'read_text',return_value='aa'):
            t.apply(state);self.assertFalse(current['tx_lpi']);self.assertTrue(t.restore(state));self.assertEqual(current,original)

if __name__=='__main__':unittest.main()
