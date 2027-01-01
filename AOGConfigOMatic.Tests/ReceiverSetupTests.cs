using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using AOGConfigOMatic.Receivers;
using NUnit.Framework;

namespace AOGConfigOMatic.Tests
{
    [TestFixture]
    public class ReceiverSetupTests
    {
        private readonly List<(string Text, Tone Tone)> told = new List<(string, Tone)>();

        [SetUp]
        public void Before() => told.Clear();

        private void Tell(string text, Tone tone) => told.Add((text, tone));

        private string Told => string.Join("\n", told.Select(t => t.Tone + ": " + t.Text));

        private static string FileOf(string name) => File.ReadAllText(Path.Combine(TestContext.CurrentContext.TestDirectory, name));

        // ---- the messages ----

        [Test]
        public void AMessageInPieces_AndSeveralInOne_AreAllRead()
        {
            byte[] ack = Ubx.Frame(0x05, 0x01, 0x06, 0x8A);
            byte[] all = Encoding.ASCII.GetBytes("rubbish$GNGGA,1*00\r\n").Concat(ack).Concat(Encoding.ASCII.GetBytes("$command,MODE,response: OK*5D\r\n")).ToArray();
            for (int size = 1; size <= all.Length; size++)
            {
                var splitter = new MessageSplitter();
                var found = new List<ReceiverMessage>();
                for (int i = 0; i < all.Length; i += size) found.AddRange(splitter.Take(all.Skip(i).Take(size).ToArray()));
                Assert.That(found.Select(f => f.Line ?? BitConverter.ToString(f.Frame!)),
                    Is.EqualTo(new[] { "$GNGGA,1*00", BitConverter.ToString(ack), "$command,MODE,response: OK*5D" }), "in pieces of " + size);
            }
        }

        [Test]
        public void AFrameDamagedOnTheWay_DoesNotSwallowTheNextMessage()
        {
            byte[] bad = Ubx.Frame(0x05, 0x01, 0x06, 0x8A);
            bad[6] ^= 1;
            List<ReceiverMessage> found = new MessageSplitter().Take(bad.Concat(Encoding.ASCII.GetBytes("$GNVTG,2*00\r\n")).ToArray());
            Assert.That(found.Select(f => f.Line), Is.EqualTo(new[] { "$GNVTG,2*00" }));
        }

        // ---- UM982 ----

        [TestCase(115200)]
        [TestCase(460800)]
        [TestCase(230400)]
        [TestCase(9600)]
        public void TheUm982IsFoundAtItsOwnSpeed(int speed)
        {
            var receiver = new SimulatedUm982(speed);
            var setup = new Um982Setup(receiver, Tell);
            Assert.That(setup.Find(), Is.True);
            Assert.That(receiver.Speed, Is.EqualTo(speed));
            Assert.That(setup.Version, Is.EqualTo("UM982 R4.10Build7923"));
            Assert.That(receiver.Set, Is.Empty, "looking for it changes nothing in it");
        }

        [Test]
        public void WithNobodyThere_NothingIsFound()
        {
            var nobody = new SimulatedUm982(460800) { DeadUntil = long.MaxValue };
            Assert.That(new Um982Setup(nobody, Tell).Find(), Is.False);
            Assert.That(nobody.Now, Is.LessThan(15000), "the user does not wait for ever");
        }

        [TestCase("ConfigUM982S.txt", 115200)]
        [TestCase("ConfigUM982S.txt", 460800)]
        [TestCase("ConfigUM982D.txt", 115200)]
        [TestCase("ConfigUM982D.txt", 460800)]
        public void EverySettingOfTheUm982_IsInItAndSaved(string file, int speed)
        {
            var receiver = new SimulatedUm982(speed);
            var setup = new Um982Setup(receiver, Tell);
            Assert.That(setup.Find(), Is.True);
            Assert.That(setup.Configure(FileOf(file)), Is.True, Told);
            string[] wanted = Um982Setup.ReadConfigFile(FileOf(file)).Where(c => c != "SAVECONFIG").ToArray();
            Assert.That(wanted, Has.Length.GreaterThan(10));
            Assert.That(receiver.Saved, Is.SupersetOf(wanted));
            Assert.That(receiver.SavedSpeed, Is.EqualTo(460800));
            Assert.That(told.Any(t => t.Tone == Tone.Bad), Is.False, Told);
        }

        [TestCase(false)]
        [TestCase(true)]
        public void TheRestartForOtherSatelliteSignals_LosesNoSetting(bool withoutAWord)
        {
            var receiver = new SimulatedUm982(115200) { RestartsAtOnce = withoutAWord };
            var setup = new Um982Setup(receiver, Tell);
            setup.Find();
            Assert.That(setup.Configure(FileOf("ConfigUM982D.txt")), Is.True, Told);
            Assert.That(receiver.Restarts, Is.EqualTo(1));
            Assert.That(receiver.Saved, Does.Contain("CONFIG HEADING OFFSET 90.0 0.0").And.Contain("CONFIG RTK TIMEOUT 600").And.Contain("GPGGA COM1 0.1"));
        }

        [TestCase(115200)]
        [TestCase(460800)]
        public void APowerCutInTheMiddle_LosesNoSetting(int speed)
        {
            var receiver = new SimulatedUm982(speed) { PowerFailsAt = "GPGGA COM1 0.1" };
            var setup = new Um982Setup(receiver, Tell);
            setup.Find();
            Assert.That(setup.Configure(FileOf("ConfigUM982S.txt")), Is.True, Told);
            Assert.That(receiver.Restarts, Is.EqualTo(1));
            Assert.That(receiver.Saved, Is.SupersetOf(Um982Setup.ReadConfigFile(FileOf("ConfigUM982S.txt")).Where(c => c != "SAVECONFIG")));
            Assert.That(receiver.SavedSpeed, Is.EqualTo(460800));
        }

        [Test]
        public void ARefusedSetting_IsTold_AndTheOthersAreStillSaved()
        {
            var receiver = new SimulatedUm982(460800);
            receiver.Refused.Add("CONFIG SMOOTH HEADING 10");
            var setup = new Um982Setup(receiver, Tell);
            setup.Find();
            Assert.That(setup.Configure(FileOf("ConfigUM982S.txt")), Is.False);
            Assert.That(told.Any(t => t.Tone == Tone.Bad && t.Text.Contains("CONFIG SMOOTH HEADING 10")), Is.True, Told);
            Assert.That(receiver.Saved, Does.Contain("GPHPR COM1 0.1"));
        }

        [Test]
        public void WhenSavingIsRefused_ItIsNotCalledDone()
        {
            var receiver = new SimulatedUm982(460800);
            receiver.Refused.Add("SAVECONFIG");
            var setup = new Um982Setup(receiver, Tell);
            setup.Find();
            Assert.That(setup.Configure(FileOf("ConfigUM982S.txt")), Is.False);
            Assert.That(Told, Does.Contain("NOT SAVED"));
            Assert.That(told.Any(t => t.Tone == Tone.Good && t.Text.Contains("saved")), Is.False, Told);
        }

        [Test]
        public void ALostCommand_IsSentAgain()
        {
            var receiver = new SimulatedUm982(460800);
            var setup = new Um982Setup(receiver, Tell);
            setup.Find();
            receiver.Lose = 1;
            Assert.That(setup.Configure(FileOf("ConfigUM982S.txt")), Is.True, Told);
            Assert.That(receiver.Saved, Does.Contain("CONFIG RTK RELIABILITY 3 1"));
        }

        [Test]
        public void AReceiverThatFallsSilent_IsToldAsNotDone()
        {
            var receiver = new SimulatedUm982(460800);
            var setup = new Um982Setup(receiver, Tell);
            setup.Find();
            receiver.DeadUntil = long.MaxValue;
            Assert.That(setup.Configure(FileOf("ConfigUM982S.txt")), Is.False);
            Assert.That(told.Last().Tone, Is.EqualTo(Tone.Bad));
            Assert.That(receiver.Now, Is.LessThan(60000));
        }

        // ---- F9P ----

        [TestCase(460800)]
        [TestCase(38400)]
        [TestCase(115200)]
        public void TheF9pIsFoundAtItsOwnSpeed_WithItsFirmware(int speed)
        {
            var receiver = new SimulatedF9p(speed);
            var setup = new F9pSetup(receiver, Tell);
            Assert.That(setup.Find(), Is.True);
            Assert.That(receiver.Speed, Is.EqualTo(speed));
            Assert.That(setup.HasWantedFirmware, Is.True);
            receiver.Firmware = "FWVER=HPG 1.32";
            Assert.That(setup.Find() && !setup.HasWantedFirmware, Is.True);
        }

        [Test]
        public void EverySettingOfTheF9p_IsInIt([Values("Single.txt", "DualPosition.txt", "DualRelPos.txt")] string file, [Values(38400, 460800)] int speed,
            [Values(Ubx.KeyUart1Speed, Ubx.KeyUart2Speed)] uint port)
        {
            var receiver = new SimulatedF9p(speed) { PortKey = port };
            var setup = new F9pSetup(receiver, Tell);
            setup.Find();
            Assert.That(setup.Configure(FileOf(file)), Is.True, Told);
            List<KeyValuePair<uint, ulong>> wanted = Ubx.ReadConfigFile(FileOf(file));
            Assert.That(wanted, Has.Count.GreaterThan(1000));
            Assert.That(wanted.Where(w => receiver.Settings[w.Key] != w.Value), Is.Empty);
            Assert.That(receiver.Layers, Is.All.EqualTo(0x07), "what is left in the battery-backed memory would come back at the next start");
        }

        [Test]
        public void OneSettingTheF9pDoesNotKnow_DoesNotKeepTheOthersOut()
        {
            List<KeyValuePair<uint, ulong>> wanted = Ubx.ReadConfigFile(FileOf("Single.txt"));
            var receiver = new SimulatedF9p(460800);
            receiver.Unknown.Add(wanted[77].Key);
            var setup = new F9pSetup(receiver, Tell);
            setup.Find();
            Assert.That(setup.Configure(FileOf("Single.txt")), Is.False);
            Assert.That(Told, Does.Contain(wanted[77].Key.ToString("X8")));
            Assert.That(receiver.Settings, Has.Count.EqualTo(wanted.Count - 1));
        }

        [Test]
        public void ADamagedConfigurationFile_WritesNothing()
        {
            var receiver = new SimulatedF9p(460800);
            var setup = new F9pSetup(receiver, Tell);
            setup.Find();
            string file = FileOf("Single.txt");
            Assert.That(setup.Configure(file.Substring(0, file.Length - 40)), Is.False);
            Assert.That(receiver.Settings, Is.Empty);
            Assert.That(Told, Does.Contain("line 20"));
        }

        [Test]
        public void TheCablePulledOut_IsNoQuietSuccess()
        {
            var receiver = new SimulatedF9p(460800);
            var setup = new F9pSetup(receiver, Tell);
            setup.Find();
            receiver.PulledOut = true;
            Assert.That(() => setup.Configure(FileOf("Single.txt")), Throws.InstanceOf<IOException>());
        }

        [Test]
        public void TheUpdaterGetsTheSpeedsItGotBefore()
        {
            Assert.That(UBlox.UBloxControl.UpdaterArguments("COM7", 460800), Is.EqualTo(@"-p \\.\COM7 -b 460800:9600:460800 -a 1 --no-fis 1 -s 1 -t 1 -v 1 UBX113.bin"));
            Assert.That(UBlox.UBloxControl.UpdaterArguments("COM7", 38400), Does.Contain("-b 38400:38400:460800"));
        }
    }
}
