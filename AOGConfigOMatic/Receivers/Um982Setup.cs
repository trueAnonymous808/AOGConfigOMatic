using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace AOGConfigOMatic.Receivers
{
    /// <summary>Setting up a Unicore UM982 with its text commands, each answered with "$command,...,response: OK".</summary>
    public sealed class Um982Setup : ReceiverSetup
    {
        private const int AnswerMs = 800, SaveMs = 5000, RestartMs = 20000;
        private const string SaveCommand = "SAVECONFIG";

        public Um982Setup(ISerialLink link, Action<string, Tone> tell) : base(link, tell) { }

        protected override int[] Speeds => new[] { 460800, 115200, 230400, 921600, 38400, 57600, 9600 };

        /// <summary>The receiver's own words about itself, once found.</summary>
        public string Version { get; private set; } = "";

        protected override bool IsThere()
        {
            bool there = false;
            // the answer to the command comes before the version itself: that alone is enough of a sign
            Ask(Command("VERSIONA"), 400, m =>
            {
                if (m.Line == null) return false;
                if (IsAnswer(m.Line, "VERSIONA", out _)) there = true;
                if (!m.Line.StartsWith("#VERSION", StringComparison.OrdinalIgnoreCase)) return false;
                there = true;
                Version = ReadVersion(m.Line);
                return true;
            }, 2);
            return there;
        }

        public static byte[] Command(string command) => Encoding.ASCII.GetBytes(command + "\r\n");

        /// <summary>"#VERSIONA,97,GPS,...;"UM982","R4.10Build7923",...": the receiver and its firmware.</summary>
        public static string ReadVersion(string line)
        {
            int semicolon = line.IndexOf(';');
            if (semicolon < 0) return "";
            return string.Join(" ", line.Substring(semicolon + 1).Split(',').Take(2).Select(p => p.Trim().Trim('"')));
        }

        /// <summary>"$command,GPGGA COM1 0.1,response: OK*45": whether it answers this command, and whether it was taken.</summary>
        public static bool IsAnswer(string line, string command, out string response)
        {
            response = "";
            const string head = "$command,";
            int at = line.IndexOf(",response:", StringComparison.OrdinalIgnoreCase);
            if (at < head.Length || !line.StartsWith(head, StringComparison.OrdinalIgnoreCase)) return false;
            if (!string.Equals(OneSpace(line.Substring(head.Length, at - head.Length)), OneSpace(command), StringComparison.OrdinalIgnoreCase)) return false;
            response = line.Substring(at + 10).Split('*')[0].Trim();
            return true;
        }

        private static string OneSpace(string s) => Regex.Replace(s.Trim(), @"\s+", " ");

        /// <summary>The commands of a configuration file, one a line, without its "Version" head.</summary>
        public static List<string> ReadConfigFile(string text) => text.Split('\n')
            .Select(l => OneSpace(l.Trim().TrimStart('\uFEFF')))
            .Where(l => l.Length > 0 && !l.StartsWith("Version", StringComparison.OrdinalIgnoreCase) && !l.StartsWith("//", StringComparison.Ordinal))
            .ToList();

        /// <summary>What the receiver is set to now, in its own words.</summary>
        public void ShowSettings()
        {
            foreach (string question in new[] { "MODE", "CONFIG", "UNILOGLIST" })
            {
                // the answer's length is not known: everything in half a second belongs to it
                Ask(Command(question), 500, m =>
                {
                    if (m.Line != null && NameOf(m) == null && !IsAnswer(m.Line, question, out _)) Tell(m.Line, Tone.Detail);
                    return false;
                }, 1);
            }
        }

        private enum Answer { Ok, Refused, None }

        private Answer Send(string command)
        {
            string response = "";
            bool answered = Ask(Command(command), command == SaveCommand ? SaveMs : AnswerMs,
                m => m.Line != null && IsAnswer(m.Line, command, out response), command == SaveCommand ? 2 : 1);
            if (!answered) return Answer.None;
            if (response.StartsWith("OK", StringComparison.OrdinalIgnoreCase))
            {
                Tell(command + " - OK", Tone.Detail);
                return Answer.Ok;
            }
            Tell(command + " - refused: " + response, Tone.Bad);
            return Answer.Refused;
        }

        public override bool Configure(string fileText)
        {
            List<string> commands = ReadConfigFile(fileText);
            if (commands.Count == 0)
            {
                Tell("There is no setting in the configuration file.", Tone.Bad);
                return false;
            }
            if (!commands.Contains(SaveCommand, StringComparer.OrdinalIgnoreCase)) commands.Add(SaveCommand);
            // another set of satellite signals makes the receiver start again, and what was not saved yet is lost: it goes first
            commands = commands.Where(MayRestart).Concat(commands.Where(c => !MayRestart(c))).ToList();

            var bad = new List<string>();
            bool sentAgain = false;
            int speedWanted = link.Speed;
            for (int i = 0; i < commands.Count; i++)
            {
                string command = commands[i];
                Progress?.Invoke(i + 1, commands.Count);

                int newSpeed = SpeedIn(command);
                if (newSpeed > 0) speedWanted = newSpeed;
                Answer answer = Send(command);
                for (int n = 1; answer == Answer.None && n < Tries; n++)
                {
                    // nobody answers: the receiver's port has the speed it was just given, or it is starting again
                    int speedBefore = link.Speed;
                    if (!FindAgain(speedWanted))
                    {
                        Tell("The receiver does not answer any more. Not everything is set: look at the cable and the power, connect again and configure again.", Tone.Bad);
                        return false;
                    }
                    bool gotItsSpeed = link.Speed != speedBefore && link.Speed == speedWanted;
                    if (!gotItsSpeed && !sentAgain)
                    {
                        // if it started again, all that was set but not saved is lost
                        sentAgain = true;
                        Tell("The receiver did not answer for a while: all its settings are sent once more.");
                        bad.Clear();
                        i = -1;
                        break;
                    }
                    answer = Send(command);
                }
                if (i < 0) continue;
                if (answer == Answer.None) Tell(command + " - no answer", Tone.Bad);
                if (answer != Answer.Ok) bad.Add(command);
            }

            if (bad.Count > 0)
            {
                Tell(bad.Contains(SaveCommand)
                    ? "NOT SAVED: the settings are lost when the receiver is switched off. Configure again."
                    : "Saved, but the receiver did not take " + bad.Count + " of the " + commands.Count + " settings: " + string.Join("; ", bad), Tone.Bad);
            }
            else Tell("All " + commands.Count + " settings taken and saved.", Tone.Good);
            TellWhatComes();
            return bad.Count == 0;
        }

        private bool FindAgain(int speedWanted)
        {
            long until = link.Now + RestartMs;
            do
            {
                if (Find(link.Speed, speedWanted)) return true;
            } while (link.Now < until);
            return false;
        }

        private static bool MayRestart(string command) => command.StartsWith("CONFIG SIGNALGROUP", StringComparison.OrdinalIgnoreCase);

        private static int SpeedIn(string command)
        {
            Match m = Regex.Match(command, @"^CONFIG COM\d (\d{4,7})$", RegexOptions.IgnoreCase);
            return m.Success ? int.Parse(m.Groups[1].Value) : 0;
        }
    }
}
