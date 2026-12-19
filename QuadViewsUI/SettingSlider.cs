// MIT License
//
// Copyright(c) 2026 Matthieu Bucchianeri
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this softwareand associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

using System;
using System.ComponentModel;
using System.Drawing;
using System.Windows.Forms;

namespace QuadViewsUI
{
    // A slider for a percentage, with its name and its value.
    public class SettingSlider : UserControl
    {
        readonly Label CaptionLabel = new Label { Dock = DockStyle.Fill, TextAlign = ContentAlignment.MiddleLeft };
        readonly TrackBar Slider = new TrackBar { AutoSize = false, Dock = DockStyle.Fill, Maximum = 100, TickStyle = TickStyle.None };
        readonly Label ValueLabel = new Label { Dock = DockStyle.Fill, TextAlign = ContentAlignment.MiddleLeft };
        int CurrentValue;
        string CurrentDetails = "";

        public event EventHandler ValueEdited;

        public SettingSlider()
        {
            var layout = new TableLayoutPanel { ColumnCount = 3, Dock = DockStyle.Fill, RowCount = 1 };
            layout.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 160F));
            layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
            layout.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 110F));
            layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));
            layout.Controls.Add(CaptionLabel, 0, 0);
            layout.Controls.Add(Slider, 1, 0);
            layout.Controls.Add(ValueLabel, 2, 0);
            Controls.Add(layout);

            Slider.Scroll += (sender, e) =>
            {
                Value = Slider.Value;
                ValueEdited?.Invoke(this, EventArgs.Empty);
            };
        }

        public string Caption
        {
            get => CaptionLabel.Text;
            set
            {
                CaptionLabel.Text = value;
                Slider.AccessibleName = value;
            }
        }

        public int Minimum
        {
            get => Slider.Minimum;
            set => Slider.Minimum = value;
        }

        public int Maximum
        {
            get => Slider.Maximum;
            set => Slider.Maximum = value;
        }

        [Browsable(false), DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
        public int Value
        {
            get => CurrentValue;
            set
            {
                CurrentValue = value;
                // Values set by hand in the settings file can be outside of the range of the slider.
                Slider.Value = Math.Min(Math.Max(value, Slider.Minimum), Slider.Maximum);
                ShowValue();
            }
        }

        [Browsable(false), DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
        public string Details
        {
            get => CurrentDetails;
            set
            {
                CurrentDetails = value;
                ShowValue();
            }
        }

        void ShowValue()
        {
            ValueLabel.Text = CurrentValue + "%" + (CurrentDetails != "" ? " (" + CurrentDetails + ")" : "");
        }
    }
}
