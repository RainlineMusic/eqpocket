#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Filter.h"
using namespace juce;
constexpr int N=12, L=4096;
const StringArray shapes{"Off","Bell","Low Shelf","High Shelf","Low Cut","High Cut","Notch"};
struct Band {
    AudioParameterChoice* type;
    AudioParameterFloat *hz,*gain,*q;
    Filter filter;
    Memory mem[2];
    double f=0,d=0,r=0;
    int last=-1;
    void update(double sr,double alpha){
        int t=type->getIndex();
        if(t!=last){ last=t; mem[0]=mem[1]={}; alpha=1; }
        f+=alpha*(hz->get()-f);
        d+=alpha*(gain->get()-d);
        r+=alpha*(q->get()-r);
        if(t) filter.set(t,f,d,r,sr);
    }
};
struct EQ : AudioProcessor {
    Band bands[N];
    AudioParameterBool* bypass;
    AudioParameterFloat* out;
    SmoothedValue<float> level,wet;
    std::atomic<float> samples[L]{};
    std::atomic<int> head{0};
    EQ():AudioProcessor(BusesProperties().withInput("Input",AudioChannelSet::stereo(),true)
        .withOutput("Output",AudioChannelSet::stereo(),true)){
        int i=0;
        for(auto& b:bands){
            String id=String(++i)+"_";

            String name="Band "+String(i)+" ";
            addParameter(b.type=new AudioParameterChoice(ParameterID{id+"type",1},name+"Type",shapes,0));
            addParameter(b.hz=new AudioParameterFloat(ParameterID{id+"hz",1},name+"Hz",NormalisableRange<float>(20,20000,0,0.23f),1000));
            addParameter(b.gain=new AudioParameterFloat(ParameterID{id+"gain",1},name+"dB",-18,18,0));
            addParameter(b.q=new AudioParameterFloat(ParameterID{id+"q",1},name+"Q",NormalisableRange<float>(0.15f,24,0,0.24f),0.7071f));
        }
        addParameter(out=new AudioParameterFloat(ParameterID{"output",1},"Output dB",-24,12,0));
        addParameter(bypass=new AudioParameterBool(ParameterID{"bypass",1},"Bypass",false));
    }
    bool isBusesLayoutSupported(const BusesLayout& l)const override{
        auto s=l.getMainInputChannelSet();
        return s==l.getMainOutputChannelSet() && (s==AudioChannelSet::mono()||s==AudioChannelSet::stereo());
    }
    void prepareToPlay(double sr,int) override{
        for(auto& b:bands)b.last=-1;
        level.reset(sr,0.01); wet.reset(sr,0.005);
        level.setCurrentAndTargetValue(Decibels::decibelsToGain(out->get()));
        wet.setCurrentAndTargetValue(bypass->get()?0.f:1.f);
        for(auto& v:samples)v.store(0);
    }
    void processBlock(AudioBuffer<float>& a,MidiBuffer&) override{
        ScopedNoDenormals guard;
        auto sr=getSampleRate();
        level.setTargetValue(Decibels::decibelsToGain(out->get()));
        wet.setTargetValue(bypass->get()?0.f:1.f);
        int h=head.load();
        auto data=a.getArrayOfWritePointers();
        for(int i=0;i<a.getNumSamples();i+=16){
            int end=std::min(i+16,a.getNumSamples());
            double alpha=1-std::exp(-(end-i)/(sr*0.006));
            for(auto& b:bands)b.update(sr,alpha);
            for(int j=i;j<end;j++){
                float vol=level.getNextValue(),mix=wet.getNextValue(),mono=0;
                for(int c=0;c<a.getNumChannels();c++){
                    float& v=data[c][j];
                    double z=v;
                    for(auto& b:bands)if(b.last)z=b.mem[c].tick(z,b.filter);
                    v=float(v+mix*(z*vol-v));
                    mono+=v;
                }
                samples[h].store(mono/a.getNumChannels(),std::memory_order_relaxed);
                h=(h+1)%L;
            }
        }
        head.store(h);
    }
    void getStateInformation(MemoryBlock& dst)override{
        MemoryOutputStream stream(dst,false);
        for(auto* p:getParameters())stream.writeFloat(p->getValue());
    }
    void setStateInformation(const void* src,int n)override{
        if(n!=getParameters().size()*4)return;
        MemoryInputStream stream(src,size_t(n),false);
        for(auto* p:getParameters())p->setValueNotifyingHost(stream.readFloat());
    }
    AudioProcessorParameter* getBypassParameter()const override{return bypass;}
    void releaseResources()override{}
    const String getName()const override{return "EQ Pocket";}
    bool acceptsMidi()const override{return false;}
    bool producesMidi()const override{return false;}
    bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return 0;}
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const String getProgramName(int)override{return {};}
    void changeProgramName(int,const String&)override{}
    bool hasEditor()const override{return true;}
    AudioProcessorEditor* createEditor()override;
};
struct Panel final: AudioProcessorEditor, private Timer {
    EQ& eq;
    int sel=0,drag=-1;
    ComboBox shape;
    TextButton power{"Bypass"};
    Slider knobs[4];
    bool moving[4]{};
    dsp::FFT fft{12};
    float buf[2*L]{},spectrum[L/2]{};
    Panel(EQ& owner):AudioProcessorEditor(owner),eq(owner){
        addAndMakeVisible(shape);
        shape.addItemList(shapes,1);
        shape.onChange=[this]{set(eq.bands[sel].type,float(shape.getSelectedItemIndex()));};
        addAndMakeVisible(power);
        power.onClick=[this]{set(eq.bypass,eq.bypass->get()?0.f:1.f);};
        for(int i=0;i<4;i++){
            auto& k=knobs[i];
            addAndMakeVisible(k);
            k.setSliderStyle(Slider::LinearHorizontal);
            k.setTextBoxStyle(Slider::TextBoxRight,false,78,25);
            k.setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);
            k.setColour(Slider::trackColourId,Colour(0xff54d9c0));
            auto range=param(i)->getNormalisableRange();
            k.setRange(range.start,range.end,i==0?0.1:0.01);
            k.setSkewFactor(range.skew);
            k.setDoubleClickReturnValue(true,i==0?1000:i==2?0.71:0);
            k.onDragStart=[this,i]{moving[i]=true;param(i)->beginChangeGesture();};
            k.onDragEnd=[this,i]{moving[i]=false;param(i)->endChangeGesture();};
            k.onValueChange=[this,i]{
                auto v=float(knobs[i].getValue());
                if(moving[i])write(param(i),v);
                else set(param(i),v);
            };
        }
        setResizable(true,true); setResizeLimits(940,480,1800,1100); setSize(1100,600);
        timerCallback(); startTimerHz(30);
    }
    AudioParameterFloat* param(int i){
        auto& b=eq.bands[sel];
        return i==0?b.hz:i==1?b.gain:i==2?b.q:eq.out;
    }
    static void write(RangedAudioParameter* p,float v){p->setValueNotifyingHost(p->convertTo0to1(v));}
    static void set(RangedAudioParameter* p,float v){p->beginChangeGesture();write(p,v);p->endChangeGesture();}
    void resized()override{
        power.setBounds(getWidth()-110,12,88,28);
        shape.setBounds(22,getHeight()-46,130,30);
        int width=(getWidth()-180)/4;
        for(int i=0;i<4;i++)knobs[i].setBounds(165+i*width,getHeight()-48,width-8,34);
    }
    void timerCallback()override{
        shape.setSelectedItemIndex(eq.bands[sel].type->getIndex(),dontSendNotification);
        power.setToggleState(eq.bypass->get(),dontSendNotification);
        for(int i=0;i<4;i++)if(!knobs[i].isMouseButtonDown()&&!knobs[i].isMouseOverOrDragging())
            knobs[i].setValue(param(i)->get(),dontSendNotification);
        int h=eq.head.load();
        for(int i=0;i<L;i++)buf[i]=eq.samples[(h+i)%L].load()*(0.5f-0.5f*std::cos(MathConstants<float>::twoPi*i/L));
        fft.performFrequencyOnlyForwardTransform(buf,true);
        for(int i=0;i<L/2;i++)spectrum[i]=std::max(buf[i]*4/L,spectrum[i]*0.84f);
        repaint();
    }
    float right()const{return float(getWidth()-48);}
    float bottom()const{return float(getHeight()-112);}
    float X(double f)const{return float(36+(right()-36)*std::log10(f/20)/3);}
    double freq(float x)const{return 20*std::pow(1000.,jlimit(0.f,1.f,(x-36)/(right()-36)));}
    float Y(double d)const{return float(70+(18-d)*(bottom()-70)/36);}
    float gain(float y)const{return jlimit(-18.f,18.f,18-(y-70)*36/(bottom()-70));}
    Point<float> node(Band& b)const{return {X(b.hz->get()),Y(b.type->getIndex()<4?b.gain->get():0)};}
    int hit(Point<float> p){
        for(int i=N-1;i>=0;i--)if(eq.bands[i].type->getIndex()&&node(eq.bands[i]).getDistanceFrom(p)<13)return i;
        return -1;
    }
    void mouseDoubleClick(const MouseEvent& e)override{
        if(e.y<54||e.y>bottom()+12||hit(e.position)>=0)return;
        for(int i=0;i<N;i++){
            auto& b=eq.bands[i];
            if(b.type->getIndex())continue;
            sel=i; set(b.hz,float(freq(e.position.x))); set(b.gain,gain(e.position.y));
            set(b.q,1); set(b.type,1); break;
        }
    }
    void mouseDown(const MouseEvent& e)override{
        int i=hit(e.position); if(i<0)return;
        sel=i; auto& b=eq.bands[i];
        if(e.mods.isPopupMenu()){set(b.type,0);return;}
        drag=i; b.hz->beginChangeGesture(); b.gain->beginChangeGesture();
    }
    void mouseDrag(const MouseEvent& e)override{
        if(drag<0)return;
        auto& b=eq.bands[drag];
        write(b.hz,float(freq(e.position.x)));
        if(b.type->getIndex()<4)write(b.gain,gain(e.position.y));
    }
    void mouseUp(const MouseEvent&)override{
        if(drag<0)return;
        auto& b=eq.bands[drag]; b.hz->endChangeGesture(); b.gain->endChangeGesture(); drag=-1;
    }
    void mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& w)override{
        int i=hit(e.position); if(i<0)return;
        sel=i; auto* q=eq.bands[i].q;
        set(q,jlimit(0.15f,24.f,q->get()*std::exp(w.deltaY*1.6f)));
    }
    void paint(Graphics& g)override{
        const int W=getWidth(),H=getHeight();
        Colour mint(0xff65f3cd), muted(0xff93a2b9);
        g.fillAll(Colour(0xff10131c));
        g.setColour(Colour(0xff191e2a));
        g.fillRect(0,0,W,52); g.fillRect(0,H-80,W,80);
        g.setColour(mint); g.setFont(21.f); g.drawText("EQ Pocket",22,0,140,52,Justification::centredLeft);
        g.setColour(muted); g.setFont(13.f);
        g.drawText("RAINLINE MUSIC",150,0,140,52,Justification::centredLeft);
        g.drawText("Double-click to add     /     Scroll for Q     /     Right-click to remove",290,0,W-420,52,Justification::centredRight);
        for(int d=-18;d<=18;d+=6){
            g.setColour(muted.withAlpha(d==0?0.45f:0.14f)); g.drawHorizontalLine(int(Y(d)),36,right());
            g.setColour(muted);g.drawText(String(d),W-42,int(Y(d))-10,38,20,Justification::centred);
        }
        for(int f:{20,30,40,50,60,70,80,90,100,200,300,400,500,600,700,800,900,1000,2000,3000,4000,5000,6000,7000,8000,9000,10000,20000}){
            int x=int(X(f));
            g.setColour(muted.withAlpha(0.1f));g.drawVerticalLine(x,70,bottom());
            int n=f;while(n%10==0)n/=10;
            if(n==1||n==2||n==5){
                g.setColour(muted);g.drawText(f>=1000?String(f/1000)+"k":String(f),x-24,H-108,48,22,Justification::centred);
            }
        }
        double sr=std::max(8000.,eq.getSampleRate());
        Filter filters[N];bool active[N];
        for(int i=0;i<N;i++){
            auto& b=eq.bands[i];int t=b.type->getIndex();active[i]=t!=0;
            if(t)filters[i].set(t,b.hz->get(),b.gain->get(),b.q->get(),sr);
        }
        Path fill,total,single;
        fill.startNewSubPath(36,bottom());
        for(int x=36;x<=int(right());x++){
            double f=freq(float(x)),w=std::tan(MathConstants<double>::pi*std::min(0.49999,f/sr));
            int bin=jlimit(1,L/2-1,int(f*L/sr+0.5));
            float a=jlimit(0.f,1.f,1+Decibels::gainToDecibels(spectrum[bin])/90);
            fill.lineTo(float(x),bottom()-a*(bottom()-70));
            double db=0,one=0;
            for(int i=0;i<N;i++)if(active[i]){
                double v=Decibels::gainToDecibels(filters[i].magnitude(w));
                db+=v;if(i==sel)one=v;
            }
            if(x==36){total.startNewSubPath(36,Y(db));single.startNewSubPath(36,Y(one));}
            else{total.lineTo(float(x),Y(db));single.lineTo(float(x),Y(one));}
        }
        fill.lineTo(right(),bottom());fill.closeSubPath();
        auto colour=[](int i){return Colour::fromHSV(std::fmod(0.45f+i*0.618f,1.f),0.56f,1.f,1.f);};
        {
            Graphics::ScopedSaveState save(g);g.reduceClipRegion(35,69,W-82,H-180);
            g.setGradientFill(ColourGradient(Colour(0xaa94acde),0,70,Colour(0x18496193),0,bottom(),false));g.fillPath(fill);
            g.setColour(colour(sel).withAlpha(0.6f));g.strokePath(single,PathStrokeType(1.f));
            g.setColour(eq.bypass->get()?muted:mint);g.strokePath(total,PathStrokeType(2.4f));
        }
        for(int i=0;i<N;i++)if(active[i]){
            auto p=node(eq.bands[i]);
            g.setColour(colour(i).withAlpha(0.18f));g.fillEllipse(p.x-13,p.y-13,26,26);
            g.setColour(colour(i));g.fillEllipse(p.x-7,p.y-7,14,14);
            if(i==sel){g.setColour(Colours::white);g.drawEllipse(p.x-10,p.y-10,20,20,1.5f);}
        }
        g.setColour(colour(sel));g.drawText("BAND  "+String(sel+1),22,H-73,130,24,Justification::centredLeft);
        const char* labels[]={"FREQUENCY   Hz","GAIN   dB","Q","OUTPUT   dB"};
        g.setColour(muted);
        for(int i=0;i<4;i++)g.drawText(labels[i],knobs[i].getX()+6,H-73,165,24,Justification::centredLeft);
    }
};
AudioProcessorEditor* EQ::createEditor(){return new Panel(*this);}
AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new EQ();}
